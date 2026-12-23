// PC keys for in-mission unit commands. Fork-local.

#include "AVPE/NativeUnitCommands.h"

#include "AVPE/NativeMenuItems.h"

#include <lucent/log.h>

#include <algorithm>
#include <string_view>
#include <utility>

namespace AVPE
{
	namespace
	{
		using NativeInputCallbacks::FindRegistered;

		NativeUnitCommands s_process_commands;

		// CCRC32::GetCRC: CRC-32 without the final inversion.
		constexpr u32 GetCrc(const std::string_view name)
		{
			u32 crc = 0xFFFFFFFF;
			for (const char character : name)
			{
				crc ^= static_cast<u8>(character);
				for (int bit = 0; bit < 8; bit++)
					crc = (crc >> 1) ^ ((crc & 1) != 0 ? 0xEDB88320 : 0);
			}
			return crc;
		}

		// What GAvPMenu::ItemActivated calls for each context item.
		constexpr std::array<std::pair<u32, u32>, 15> ContextCommands{{
			{GetCrc("Marine_AttackDwimButton"), Symbol::CommandAttack__11GAvPPointerFb},
			{GetCrc("Alien_AttackDwimButton"), Symbol::CommandAttack__11GAvPPointerFb},
			{GetCrc("Predator_AttackDwimButton"), Symbol::CommandAttack__11GAvPPointerFb},
			{GetCrc("Marine_HealChangingButton"), Symbol::CommandHeal__11GAvPPointerFv},
			{GetCrc("Marine_RepairChangingButton"), Symbol::CommandHeal__11GAvPPointerFv},
			{GetCrc("Marine_PickUpDwimButton"), Symbol::CommandPickUp__11GAvPPointerFv},
			{GetCrc("Alien_PickUpDwimButton"), Symbol::CommandPickUp__11GAvPPointerFv},
			{GetCrc("Predator_PickUpDwimButton"), Symbol::CommandPickUp__11GAvPPointerFv},
			{GetCrc("Marine_EnterDwimButton"), Symbol::CommandEnter__11GAvPPointerFv},
			{GetCrc("Alien_EnterDwimButton"), Symbol::CommandEnter__11GAvPPointerFv},
			{GetCrc("Alien_EatDwimButton"), Symbol::CommandEat__11GAvPPointerFv},
			{GetCrc("Alien_SpreadEggsDwimButton"), Symbol::CommandSpreadEggs__11GAvPPointerFv},
			{GetCrc("Alien_EmbarkCarrierDwimButton"), Symbol::CommandEmbarkCarrier__11GAvPPointerFv},
			{GetCrc("Predator_EnterChangingButton"), Symbol::CommandGoToSkullKeeper__11GAvPPointerFv},
			{GetCrc("Predator_EnterDwimButton"), Symbol::CommandGoToSkullKeeper__11GAvPPointerFv},
		}};

		bool ReadSelectionCount(const NativeInputCallbacks::Access& read, u32* count)
		{
			u32 pointer = 0;
			u32 selection = 0;
			return read.word(NativeUnitCommands::PointerInstance, &pointer) && read.is_object(pointer) &&
			       read.word(pointer + NativeUnitCommands::SelectionOffset, &selection) && selection != 0 &&
			       read.word(selection + 4, count);
		}
	} // namespace

	bool NativeUnitCommands::Begin(const std::initializer_list<Action> actions, const char letter, const u32 hotkey)
	{
		if (m_next < m_count)
			return false;
		m_count = 0;
		for (const Action action : actions)
			m_actions[m_count++] = action;
		m_next = 0;
		m_letter = letter;
		m_hotkey = hotkey;
		return true;
	}

	bool NativeUnitCommands::CardOrder(const char letter)
	{
		std::lock_guard lock(m_mutex);
		if (letter < 'A' || letter > 'Z')
			return false;
		return Begin({Action::OpenCard, Action::FireCardOrder, Action::RestoreCard}, letter);
	}

	bool NativeUnitCommands::RecallGroup(const u32 group)
	{
		std::lock_guard lock(m_mutex);
		return group < GroupHotkeys.size() && Begin({Action::CloseCard, Action::FireMenuItem}, 0, GroupHotkeys[group]);
	}

	bool NativeUnitCommands::AssignGroup(const u32 group)
	{
		std::lock_guard lock(m_mutex);
		return group < GroupHotkeys.size() &&
		       Begin({Action::CloseCard, Action::PressGrouping, Action::FireMenuItem, Action::ReleaseGrouping}, 0,
				   GroupHotkeys[group]);
	}

	bool NativeUnitCommands::JumpToEvent()
	{
		std::lock_guard lock(m_mutex);
		return Begin({Action::CloseCard, Action::FireMenuItem}, 0, EventHotkey);
	}

	bool NativeUnitCommands::JumpToBase()
	{
		std::lock_guard lock(m_mutex);
		return Begin({Action::CloseCard, Action::FireMenuItem}, 0, BaseHotkey);
	}

	bool NativeUnitCommands::UseSpecial()
	{
		std::lock_guard lock(m_mutex);
		return Begin({Action::CloseCard, Action::FireMenuItem}, 0, SpecialHotkey);
	}

	void NativeUnitCommands::SeeKeyboardOrMouse()
	{
		std::lock_guard lock(m_mutex);
		m_keep_card = true;
	}

	void NativeUnitCommands::Arm(const char letter)
	{
		m_armed.store(letter, std::memory_order_relaxed);
	}

	bool NativeUnitCommands::PlaceArmed()
	{
		const char letter = m_armed.exchange(0, std::memory_order_relaxed);
		if (letter == 0)
			return false;
		if (!CardOrder(letter))
			lucent::info("avpe-unit-commands", "order {} not placed: an earlier command still runs", letter);
		return true;
	}

	bool NativeUnitCommands::Disarm()
	{
		return m_armed.exchange(0, std::memory_order_relaxed) != 0;
	}

	void NativeUnitCommands::SeeContexts(
		const u32 menu, const u32 menu_vtable, const NativeInputCallbacks::Access& read)
	{
		u32 items = 0;
		u32 count = 0;
		if ((menu_vtable != Symbol::__vt__9GMarineUI && menu_vtable != Symbol::__vt__8GAlienUI &&
				menu_vtable != Symbol::__vt__11GPredatorUI) ||
			!read.word(menu + ContextItemsOffset, &items) || items == 0 ||
			!read.word(menu + ContextCountOffset, &count) || count > MaxContexts)
		{
			return;
		}
		m_contexts = {};
		for (u32 index = 0; index < count; index++)
		{
			u32 item = 0;
			u32 action = 0;
			if (read.word(items + index * sizeof(u32), &item) && item != 0 &&
				read.word(item + NativeMenuItems::ItemActionOffset, &action))
			{
				m_contexts[index] = action;
			}
		}
	}

	u32 NativeUnitCommands::ContextCommand(const NativeInputCallbacks::Access& read)
	{
		std::lock_guard lock(m_mutex);
		u32 hud = 0;
		u32 menu = 0;
		u32 vtable = 0;
		u32 pointer = 0;
		u32 index = 0;
		u32 selected = 0;
		if (!read.word(InGameMenuPointer, &hud) || !read.is_object(hud) || !read.word(hud + CurrentMenuOffset, &menu) ||
			menu == 0 || !read.word(menu, &vtable) || vtable != CardVtable || !read.word(PointerInstance, &pointer) ||
			!read.word(pointer + PointerContextOffset, &index) || !ReadSelectionCount(read, &selected) || selected == 0)
		{
			return 0;
		}
		if (index == MoveContext)
			return Symbol::Input_ReleaseMouse2__11GAvPPointerFP10CInputData;
		if (index >= m_contexts.size())
			return 0;
		const auto command = std::ranges::find(ContextCommands, m_contexts[index], &std::pair<u32, u32>::first);
		return command == ContextCommands.end() ? 0 : command->second;
	}

	bool NativeUnitCommands::ShouldKeepCard(const u32 input_device, const Frame& frame, const Guest& guest)
	{
		const NativeInputCallbacks::Access& read = guest.read;
		u32 pad = 0;
		u32 report = 0;
		if (read.word(input_device + PadOffset, &pad) && read.word(pad + PadButtonsWordOffset, &report) &&
			(report >> 16) != 0xFFFF)
		{
			m_keep_card = false;
		}
		u32 menu_vtable = 0;
		u32 held = 0;
		u32 pointer = 0;
		u32 selecting = 0;
		u32 selected = 0;
		return m_keep_card && !frame.card_shown && frame.menu != 0 && read.word(frame.menu, &menu_vtable) &&
		       menu_vtable != OrderingMenuVtable && read.word(frame.in_game_menu + (ShiftOffset & ~3u), &held) &&
		       (held & 0xFFFF) == 0 && read.word(PointerInstance, &pointer) && read.is_object(pointer) &&
		       read.word(pointer + PointerSelectingOffset, &selecting) && (selecting & 0xFF) == 0 &&
		       ReadSelectionCount(read, &selected) && selected != 0;
	}

	void NativeUnitCommands::Step(const u32 input_device, const Guest& guest)
	{
		std::lock_guard lock(m_mutex);
		const bool running = m_next < m_count;
		if ((!running && !m_keep_card) || !guest.dispatch_idle())
			return;

		const NativeInputCallbacks::Access& read = guest.read;
		Frame frame;
		if (!read.word(InGameMenuPointer, &frame.in_game_menu) || !read.is_object(frame.in_game_menu))
		{
			m_next = m_count;
			return;
		}
		u32 menu_vtable = 0;
		NativeInputCallbacks::Registry registry;
		if (!read.word(frame.in_game_menu + CurrentMenuOffset, &frame.menu) ||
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
		// A new selection puts the unit's menu back while the guest still counts R2 as held, so
		// the menu itself tells whether the card is up.
		frame.card_shown = menu_vtable == CardVtable;
		SeeContexts(frame.menu, menu_vtable, read);
		if (frame.card_shown && m_keep_card)
			guest.write_byte(CursorHeldAddress, 0);

		if (!running)
		{
			NativeInputCallbacks::Target target;
			u32 pending = 0;
			if (m_keep_card && frame.card_shown && read.word(frame.menu + CardPendingOffset, &pending) && pending != 0)
			{
				if (FindRegistered(frame.entries, frame.count, ToggleMenuButtonVtable, ToggleCloseFunction, &target, read))
					guest.queue(target);
				return;
			}
			if (ShouldKeepCard(input_device, frame, guest) &&
				FindRegistered(frame.entries, frame.count, ToggleMenuButtonVtable, ToggleOpenFunction, &target, read))
			{
				guest.queue(target);
			}
			return;
		}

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
			case Action::OpenCard:
			{
				if (frame.card_shown)
					return true;
				u32 selected = 0;
				if (!ReadSelectionCount(guest.read, &selected) || selected == 0)
					return false;
				if (!FindRegistered(frame.entries, frame.count, ToggleMenuButtonVtable, ToggleOpenFunction, &target,
						guest.read) ||
					!guest.queue(target))
				{
					lucent::warn("avpe-unit-commands", "the order card toggle is not registered once");
					return false;
				}
				*queued = true;
				return true;
			}
			case Action::FireCardOrder:
			{
				if (!frame.card_shown)
				{
					lucent::info("avpe-unit-commands", "the order card did not open for key {}", m_letter);
					return false;
				}
				const char* error = "";
				if (NativeMenuItems::FindCommandItem(frame.entries, frame.count, frame.menu, m_letter, &target, &error,
						guest.read) != NativeMenuItems::Status::Success)
				{
					lucent::info("avpe-unit-commands", "no order for key {}: {}", m_letter, error);
					return true;
				}
				*queued = guest.queue(target);
				if (!*queued)
					lucent::warn("avpe-unit-commands", "order {:08x} for key {} was not queued", target.object, m_letter);
				return true;
			}
			case Action::CloseCard:
			case Action::RestoreCard:
			{
				if (!frame.card_shown || (action == Action::RestoreCard && m_keep_card))
					return true;
				if (!FindRegistered(frame.entries, frame.count, ToggleMenuButtonVtable, ToggleCloseFunction, &target,
						guest.read) ||
					!guest.queue(target))
				{
					lucent::warn("avpe-unit-commands", "the order card toggle is not registered once");
					return false;
				}
				*queued = true;
				return true;
			}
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
		m_letter = 0;
		m_hotkey = 0;
		m_keep_card = false;
		m_contexts = {};
		m_armed = 0;
	}

	NativeUnitCommands& NativeUnitCommands::Process()
	{
		return s_process_commands;
	}
} // namespace AVPE
