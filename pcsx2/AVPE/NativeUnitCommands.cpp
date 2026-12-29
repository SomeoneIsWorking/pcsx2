// PC keys for in-mission unit commands. Fork-local.

#include "AVPE/NativeUnitCommands.h"

#include "AVPE/MissionIntro.h"
#include "AVPE/MissionHudModel.h"
#include "AVPE/NativeMenuItems.h"

#include <lucent/log.h>

#include <algorithm>
#include <array>

namespace AVPE
{
	namespace
	{
		using NativeInputCallbacks::FindRegistered;

		NativeUnitCommands s_process_commands;

		constexpr std::array AttackActions{MissionHudModel::NameCrc("Marine_AttackDwimButton"),
			MissionHudModel::NameCrc("Alien_AttackDwimButton"), MissionHudModel::NameCrc("Predator_AttackDwimButton")};
	} // namespace

	bool NativeUnitCommands::Begin(const std::initializer_list<Action> actions, const u32 hotkey)
	{
		if (m_waiting.size() >= MostWaiting)
			return false;
		m_waiting.push_back({actions, hotkey});
		return true;
	}

	void NativeUnitCommands::Drop()
	{
		m_waiting.clear();
		m_next = 0;
	}

	bool NativeUnitCommands::RecallGroup(const u32 group)
	{
		std::lock_guard lock(m_mutex);
		return group < GroupHotkeys.size() && Begin({Action::FireMenuItem}, GroupHotkeys[group]);
	}

	bool NativeUnitCommands::AssignGroup(const u32 group)
	{
		std::lock_guard lock(m_mutex);
		return group < GroupHotkeys.size() &&
		       Begin({Action::PressGrouping, Action::FireMenuItem, Action::ReleaseGrouping},
				   GroupHotkeys[group]);
	}

	bool NativeUnitCommands::JumpToEvent()
	{
		std::lock_guard lock(m_mutex);
		return Begin({Action::FireMenuItem}, EventHotkey);
	}

	bool NativeUnitCommands::JumpToBase()
	{
		std::lock_guard lock(m_mutex);
		return Begin({Action::FireMenuItem}, BaseHotkey);
	}

	bool NativeUnitCommands::UseSpecial()
	{
		std::lock_guard lock(m_mutex);
		return Begin({Action::FireMenuItem}, SpecialHotkey);
	}

	bool NativeUnitCommands::UseShiftedSpecial()
	{
		std::lock_guard lock(m_mutex);
		return Begin({Action::PressShift, Action::FireMenuItem, Action::ReleaseShift}, SpecialHotkey);
	}

	bool NativeUnitCommands::Pause()
	{
		std::lock_guard lock(m_mutex);
		return Begin({Action::Pause}, 0);
	}

	bool NativeUnitCommands::IsOnEnemy(const NativeInputCallbacks::Access& read)
	{
		u32 hud = 0;
		u32 menu = 0;
		u32 pointer = 0;
		u32 index = 0;
		u32 items = 0;
		u32 count = 0;
		u32 item = 0;
		u32 action = 0;
		return read.word(InGameMenuPointer, &hud) && read.is_object(hud) && read.word(hud + CurrentMenuOffset, &menu) &&
		       read.is_object(menu) && read.word(PointerInstance, &pointer) && read.is_object(pointer) &&
		       read.word(pointer + PointerContextOffset, &index) && read.word(menu + ContextCountOffset, &count) &&
		       index < count && read.word(menu + ContextItemsOffset, &items) &&
		       read.word(items + index * sizeof(u32), &item) && item != 0 &&
		       read.word(item + NativeMenuItems::ItemActionOffset, &action) &&
		       std::ranges::find(AttackActions, action) != AttackActions.end();
	}

	void NativeUnitCommands::Step(const u32 input_device, const Guest& guest)
	{
		std::lock_guard lock(m_mutex);
		if (m_waiting.empty() || !guest.dispatch_idle())
			return;

		const NativeInputCallbacks::Access& read = guest.read;
		Frame frame;
		u32 hud = 0;
		if (!read.word(InGameMenuPointer, &hud) || !read.is_object(hud))
		{
			Drop();
			return;
		}
		u32 menu_vtable = 0;
		NativeInputCallbacks::Registry registry;
		if (!read.word(hud + CurrentMenuOffset, &frame.menu) ||
			(frame.menu != 0 && !read.word(frame.menu, &menu_vtable)) ||
			!NativeInputCallbacks::ReadRegistry(input_device, read, &registry))
		{
			lucent::warn("avpe-unit-commands", "in-game menu or callback registry is unreadable");
			Drop();
			return;
		}
		frame.entries = registry.entries;
		frame.count = registry.count;
		// Until the mission's intro ends the player has no orders to give.
		if (MissionIntro::Runs(read.word))
		{
			Drop();
			return;
		}
		frame.card_shown = menu_vtable == CardVtable;
		bool queued = false;
		while (!m_waiting.empty() && !queued)
		{
			const Command& command = m_waiting.front();
			const bool goes_on = Run(command.actions[m_next++], command.hotkey, frame, guest, &queued);
			if (!goes_on || m_next == command.actions.size())
			{
				m_waiting.pop_front();
				m_next = 0;
			}
		}
	}

	bool NativeUnitCommands::Run(const Action action, const u32 hotkey, const Frame& frame, const Guest& guest, bool* queued)
	{
		NativeInputCallbacks::Target target;
		switch (action)
		{
			case Action::PressGrouping:
			case Action::ReleaseGrouping:
			{
				// The card's stances take the same d-pad events as the unit menu's groups.
				if (action == Action::PressGrouping && frame.card_shown)
					return false;
				const u32 function =
					action == Action::PressGrouping ? GroupingPressFunction : GroupingReleaseFunction;
				if (!FindRegistered(frame.entries, frame.count, GroupingButtonVtable, function, &target, guest.read) ||
					!guest.queue(target))
				{
					lucent::warn("avpe-unit-commands", "the grouping button is not registered once");
					return false;
				}
				*queued = true;
				return true;
			}
			case Action::PressShift:
			case Action::ReleaseShift:
			{
				const u32 function = action == Action::PressShift ? ShiftPressFunction : ShiftReleaseFunction;
				if (!FindRegistered(frame.entries, frame.count, ShiftButtonVtable, function, &target, guest.read) ||
					!guest.queue(target))
				{
					lucent::warn("avpe-unit-commands", "the shift button is not registered once");
					return false;
				}
				*queued = true;
				return true;
			}
			case Action::Pause:
			{
				if (!FindRegistered(frame.entries, frame.count, PauseVtable, PauseFunction, &target, guest.read) ||
					!guest.queue(target))
				{
					lucent::info("avpe-unit-commands", "the mission can't be paused now");
					return false;
				}
				*queued = true;
				return true;
			}
			case Action::FireMenuItem:
			{
				if (frame.card_shown)
				{
					lucent::info("avpe-unit-commands", "event {:08x} ignored while the order card is shown", hotkey);
					return true;
				}
				const char* error = "";
				if (NativeMenuItems::FindHotkeyItem(frame.entries, frame.count, frame.menu, hotkey, &target, &error,
						guest.read) != NativeMenuItems::Status::Success)
				{
					lucent::info("avpe-unit-commands", "no unit-menu item for event {:08x}: {}", hotkey, error);
					return true;
				}
				*queued = guest.queue(target);
				if (!*queued)
					lucent::warn("avpe-unit-commands", "item {:08x} for event {:08x} was not queued", target.object, hotkey);
				return true;
			}
		}
		return false;
	}

	void NativeUnitCommands::Reset()
	{
		std::lock_guard lock(m_mutex);
		Drop();
	}

	NativeUnitCommands& NativeUnitCommands::Process()
	{
		return s_process_commands;
	}
} // namespace AVPE
