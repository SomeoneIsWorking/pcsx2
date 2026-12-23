// PC keys for in-mission unit commands. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeInputDispatch.h"

#include <array>
#include <atomic>
#include <mutex>

namespace AVPE
{
	// Runs a PC key's unit command as a short sequence of the guest's own registered
	// GInputDevice callbacks, one per frame, each after the previous one has run.
	// The original shows the order card (Aggressive, Patrol, Waypoint, ...) only while the pad
	// holds R2, and it replaces the unit's menu. For a keyboard and mouse player it stays up
	// while units are selected, as in a PC RTS; a unit-menu command closes it for the moment.
	// The guest sends a waypoint or patrol order only when the card closes, so a kept card
	// closes for each.
	class NativeUnitCommands final
	{
	public:
		// GInputDevice::Process entry; $a0 is the device, before this frame's dispatch.
		static inline constexpr u32 InputProcessPc = Symbol::Process__12GInputDeviceFv;
		static inline constexpr u32 InGameMenuPointer = Symbol::pThe__11GInGameMenu;
		static inline constexpr u32 CurrentMenuOffset = 0x27C;
		// GInGameMenu's L1 shift and L2 grouping bytes and GAvPPointer's selecting byte: while
		// one is set, GToggleMenuButton does not open the card.
		static inline constexpr u32 ShiftOffset = 0x290;
		static inline constexpr u32 GroupingOffset = 0x291;
		static inline constexpr u32 PointerSelectingOffset = 0x1B8;
		static inline constexpr u32 CardVtable = Symbol::__vt__16GCommandListMenu;
		// The card's orders to send when it closes; 0 when there is none.
		static inline constexpr u32 CardPendingOffset = 0x298;
		// Set by the card: GAvPPointer then keeps its cursor and context index as they are.
		static inline constexpr u32 CursorHeldAddress = Symbol::bNoCursorChangeAllowMode__19GMoveDwimMenuButton;
		// GAvPMenu's context (DWIM) items by GAvPPointer's context index, and their number.
		static inline constexpr u32 ContextItemsOffset = 0x280;
		static inline constexpr u32 ContextCountOffset = 0x28C;
		static inline constexpr u32 PointerContextOffset = 0x1BC;
		static inline constexpr u32 MoveContext = 2;
		static inline constexpr u32 OrderingMenuVtable = Symbol::__vt__13GOrderingMenu;
		// GInputDevice's CPS2Input and its pad report: the buttons, active low, in the high half.
		static inline constexpr u32 PadOffset = 0x34;
		static inline constexpr u32 PadButtonsWordOffset = 0x43C;
		static inline constexpr u32 PointerInstance = Symbol::pThe__11GAvPPointer;
		// GAvPPointer's selection ZArray; its count is the second word.
		static inline constexpr u32 SelectionOffset = 0x1B0;
		static inline constexpr u32 ToggleMenuButtonVtable = Symbol::__vt__17GToggleMenuButton;
		// GToggleMenuButton::FocusKeyActivate (R2 press) and HotKeyActivate (R2 release).
		static inline constexpr u32 ToggleOpenFunction = Symbol::FocusKeyActivate__17GToggleMenuButtonFP10CInputData;
		static inline constexpr u32 ToggleCloseFunction = Symbol::HotKeyActivate__17GToggleMenuButtonFP10CInputData;
		// L2: while held, a group item creates the group instead of selecting it.
		static inline constexpr u32 GroupingButtonVtable = Symbol::__vt__15GGroupingButton;
		static inline constexpr u32 GroupingPressFunction = Symbol::FocusKeyActivate__15GGroupingButtonFP10CInputData;
		static inline constexpr u32 GroupingReleaseFunction = Symbol::HotKeyActivate__15GGroupingButtonFP10CInputData;
		// The unit menu's items by pad event, GetCRC of the event name: d-pad up, right,
		// down and left are groups 1-4 (GAvPMenu::ItemActivated SelectGroup/CreateGroup).
		static inline constexpr std::array<u32, 4> GroupHotkeys{0x9376DABF, 0xAC71B3CF, 0x2A13E8FB, 0x5139E023};
		// Right_TopClusterButton_Release (Triangle): GMiniMap::GoToBattleEvent.
		static inline constexpr u32 EventHotkey = 0x17F3FBBE;
		// Right_LeftClusterButton_Release (Square): GAvPMenu::JumpToBase.
		static inline constexpr u32 BaseHotkey = 0x26BA5594;
		// RightTopShoulderButton_Release (R1): the unit type's special (GMarineUI::ItemActivated).
		static inline constexpr u32 SpecialHotkey = 0x6A2E2A46;

		using Guest = NativeInputDispatch::CallbackQueue;

		// Host thread. Each returns false while an earlier command is still running.
		bool CardOrder(char letter);
		// group is 0..3.
		bool RecallGroup(u32 group);
		bool AssignGroup(u32 group);
		bool JumpToEvent();
		bool JumpToBase();
		bool UseSpecial();
		// An order of the card that needs a place: the next click on the ground gives it there.
		void Arm(char letter);
		char Armed() const { return m_armed.load(std::memory_order_relaxed); }
		// Gives the armed order at the pointer; false when none is armed.
		bool PlaceArmed();
		bool Disarm();
		// The player uses the keyboard or mouse, until the pad reports a button: its d-pad
		// recalls groups through the unit's menu, which the card would replace.
		void SeeKeyboardOrMouse();

		// EE thread, at InputProcessPc.
		void Step(u32 input_device, const Guest& guest);
		// GAvPPointer's command for what is under it, taking the pointer as its argument, while
		// the card stands in for the unit's menu, whose context button would run it. 0 for none.
		u32 ContextCommand(const NativeInputCallbacks::Access& read);
		void Reset();

		static NativeUnitCommands& Process();

	private:
		enum class Action : u8
		{
			OpenCard,
			FireCardOrder,
			CloseCard,
			// Close it unless it stays up for a keyboard and mouse player.
			RestoreCard,
			PressGrouping,
			FireMenuItem,
			ReleaseGrouping,
		};

		struct Frame
		{
			u32 entries = 0;
			u32 count = 0;
			u32 in_game_menu = 0;
			u32 menu = 0;
			bool card_shown = false;
		};

		static constexpr size_t MaxActions = 4;
		static constexpr size_t MaxContexts = 16;

		bool Begin(std::initializer_list<Action> actions, char letter, u32 hotkey = 0);
		void SeeContexts(u32 menu, u32 menu_vtable, const NativeInputCallbacks::Access& read);
		bool ShouldKeepCard(u32 input_device, const Frame& frame, const Guest& guest);
		// False when the rest of the sequence must not run.
		bool Run(Action action, const Frame& frame, const Guest& guest, bool* queued);

		std::mutex m_mutex;
		std::array<Action, MaxActions> m_actions{};
		size_t m_count = 0;
		size_t m_next = 0;
		char m_letter = 0;
		u32 m_hotkey = 0;
		bool m_keep_card = false;
		// The actions of the unit menu's context items, by index, from when it was last shown.
		std::array<u32, MaxContexts> m_contexts{};
		std::atomic<char> m_armed{0};
	};
} // namespace AVPE
