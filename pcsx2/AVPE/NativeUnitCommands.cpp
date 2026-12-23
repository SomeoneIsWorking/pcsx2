// PC keys for in-mission unit commands. Fork-local.

#include "AVPE/NativeUnitCommands.h"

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
		if (m_next < m_count)
			return false;
		m_count = 0;
		for (const Action action : actions)
			m_actions[m_count++] = action;
		m_next = 0;
		m_hotkey = hotkey;
		return true;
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
		if (m_next >= m_count || !guest.dispatch_idle())
			return;

		const NativeInputCallbacks::Access& read = guest.read;
		Frame frame;
		u32 hud = 0;
		if (!read.word(InGameMenuPointer, &hud) || !read.is_object(hud))
		{
			m_next = m_count;
			return;
		}
		u32 menu_vtable = 0;
		NativeInputCallbacks::Registry registry;
		if (!read.word(hud + CurrentMenuOffset, &frame.menu) ||
			(frame.menu != 0 && !read.word(frame.menu, &menu_vtable)) ||
			!NativeInputCallbacks::ReadRegistry(input_device, read, &registry))
		{
			lucent::warn("avpe-unit-commands", "in-game menu or callback registry is unreadable");
			m_next = m_count;
			return;
		}
		frame.entries = registry.entries;
		frame.count = registry.count;
		// Until the mission's intro ends the player has no orders to give.
		NativeInputCallbacks::Target intro;
		if (FindRegistered(frame.entries, frame.count, Symbol::__vt__15GSkipLevelIntro, NativeInputCallbacks::MenuItemHotKeyActivate,
				&intro, read))
		{
			m_next = m_count;
			return;
		}
		frame.card_shown = menu_vtable == CardVtable;
		bool queued = false;
		while (m_next < m_count && !queued)
		{
			if (!Run(m_actions[m_next++], frame, guest, &queued))
				m_next = m_count;
		}
	}

	bool NativeUnitCommands::Run(const Action action, const Frame& frame, const Guest& guest, bool* queued)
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
					lucent::info("avpe-unit-commands", "event {:08x} ignored while the order card is shown", m_hotkey);
					return true;
				}
				const char* error = "";
				if (NativeMenuItems::FindHotkeyItem(frame.entries, frame.count, frame.menu, m_hotkey, &target, &error,
						guest.read) != NativeMenuItems::Status::Success)
				{
					lucent::info("avpe-unit-commands", "no unit-menu item for event {:08x}: {}", m_hotkey, error);
					return true;
				}
				*queued = guest.queue(target);
				if (!*queued)
					lucent::warn("avpe-unit-commands", "item {:08x} for event {:08x} was not queued", target.object, m_hotkey);
				return true;
			}
		}
		return false;
	}

	void NativeUnitCommands::Reset()
	{
		std::lock_guard lock(m_mutex);
		m_count = 0;
		m_next = 0;
		m_hotkey = 0;
	}

	NativeUnitCommands& NativeUnitCommands::Process()
	{
		return s_process_commands;
	}
} // namespace AVPE
