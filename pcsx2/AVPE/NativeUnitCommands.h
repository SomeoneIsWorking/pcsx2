// PC keys for in-mission unit commands. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeInputDispatch.h"

#include <array>
#include <mutex>

namespace AVPE
{
	// Runs a PC key's unit command as a short sequence of the guest's own registered
	// GInputDevice callbacks, one per frame, each after the previous one has run.
	// The order card (Aggressive, Patrol, Waypoint, ...) shows only while the pad holds
	// R2 and replaces the unit's menu while shown, so an order letter opens it through
	// the R2 button's callback, fires the order and closes it again.
	class NativeUnitCommands final
	{
	public:
		// GInputDevice::Process entry; $a0 is the device, before this frame's dispatch.
		static inline constexpr u32 InputProcessPc = Symbol::Process__12GInputDeviceFv;
		static inline constexpr u32 InGameMenuPointer = Symbol::pThe__11GInGameMenu;
		static inline constexpr u32 CurrentMenuOffset = 0x27C;
		// GToggleMenuButton sets this byte of GInGameMenu while its menu is shown.
		static inline constexpr u32 CardShownOffset = 0x293;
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
		bool ShowCard(bool shown);
		// group is 0..3.
		bool RecallGroup(u32 group);
		bool AssignGroup(u32 group);
		bool JumpToEvent();
		bool JumpToBase();
		bool UseSpecial();

		// EE thread, at InputProcessPc.
		void Step(u32 input_device, const Guest& guest);
		void Reset();

		static NativeUnitCommands& Process();

	private:
		enum class Action : u8
		{
			OpenCard,
			FireCardOrder,
			CloseCard,
			PressGrouping,
			FireMenuItem,
			ReleaseGrouping,
		};

		struct Frame
		{
			u32 entries = 0;
			u32 count = 0;
			u32 in_game_menu = 0;
			bool card_shown = false;
		};

		static constexpr size_t MaxActions = 3;

		bool Begin(std::initializer_list<Action> actions, char letter, u32 hotkey = 0);
		// False when the rest of the sequence must not run.
		bool Run(Action action, const Frame& frame, const Guest& guest, bool* queued);

		std::mutex m_mutex;
		std::array<Action, MaxActions> m_actions{};
		size_t m_count = 0;
		size_t m_next = 0;
		char m_letter = 0;
		u32 m_hotkey = 0;
		// The card closes after the order when this command opened it or ShowCard(false) came meanwhile.
		bool m_opened = false;
		bool m_hide = false;
	};
} // namespace AVPE
