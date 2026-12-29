// PC keys for in-mission unit commands. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeInputDispatch.h"

#include <array>
#include <deque>
#include <initializer_list>
#include <mutex>
#include <vector>

namespace AVPE
{
	// Runs a PC key's unit command as a short sequence of the guest's own registered
	// GInputDevice callbacks, one per frame, each after the previous one has run.
	class NativeUnitCommands final
	{
	public:
		// GInputDevice::Process entry; $a0 is the device, before this frame's dispatch.
		static inline constexpr u32 InputProcessPc = Symbol::Process__12GInputDeviceFv;
		static inline constexpr u32 InGameMenuPointer = Symbol::pThe__11GInGameMenu;
		static inline constexpr u32 CurrentMenuOffset = 0x27C;
		static inline constexpr u32 CardVtable = Symbol::__vt__16GCommandListMenu;
		// GAvPMenu's context (DWIM) items by GAvPPointer's context index, and their number.
		static inline constexpr u32 ContextItemsOffset = 0x280;
		static inline constexpr u32 ContextCountOffset = 0x28C;
		static inline constexpr u32 PointerContextOffset = 0x1BC;
		static inline constexpr u32 PointerInstance = Symbol::pThe__11GAvPPointer;
		// L2: while held, a group item creates the group instead of selecting it.
		static inline constexpr u32 GroupingButtonVtable = Symbol::__vt__15GGroupingButton;
		static inline constexpr u32 GroupingPressFunction = Symbol::FocusKeyActivate__15GGroupingButtonFP10CInputData;
		static inline constexpr u32 GroupingReleaseFunction = Symbol::HotKeyActivate__15GGroupingButtonFP10CInputData;
		// L1: while held, a unit's special item gives its second order.
		static inline constexpr u32 ShiftButtonVtable = Symbol::__vt__12GShiftButton;
		static inline constexpr u32 ShiftPressFunction = Symbol::FocusKeyActivate__12GShiftButtonFP10CInputData;
		static inline constexpr u32 ShiftReleaseFunction = Symbol::HotKeyActivate__12GShiftButtonFP10CInputData;
		// The unit menu's items by pad event, GetCRC of the event name: d-pad up, right,
		// down and left are groups 1-4 (GAvPMenu::ItemActivated SelectGroup/CreateGroup).
		static inline constexpr std::array<u32, 4> GroupHotkeys{0x9376DABF, 0xAC71B3CF, 0x2A13E8FB, 0x5139E023};
		// Right_TopClusterButton_Release (Triangle): GMiniMap::GoToBattleEvent.
		static inline constexpr u32 EventHotkey = 0x17F3FBBE;
		// Right_LeftClusterButton_Release (Square): GAvPMenu::JumpToBase.
		static inline constexpr u32 BaseHotkey = 0x26BA5594;
		// RightTopShoulderButton_Release (R1): the unit type's special (GMarineUI::ItemActivated).
		static inline constexpr u32 SpecialHotkey = 0x6A2E2A46;

		// Start: opens the pause menu, unless the mission is over or another menu holds the player.
		static inline constexpr u32 PauseVtable = Symbol::__vt__13GPauseHandler;
		static inline constexpr u32 PauseFunction = Symbol::Input_Pause__13GPauseHandlerFP10CInputData;

		using Guest = NativeInputDispatch::CallbackQueue;

		// Host thread. Each returns false while an earlier command is still running.
		// group is 0..3.
		bool RecallGroup(u32 group);
		bool AssignGroup(u32 group);
		bool JumpToEvent();
		bool JumpToBase();
		bool UseSpecial();
		bool UseShiftedSpecial();
		bool Pause();
		// EE thread, at InputProcessPc.
		void Step(u32 input_device, const Guest& guest);
		// The pointer is on something the selected units would attack.
		static bool IsOnEnemy(const NativeInputCallbacks::Access& read);
		void Reset();

		static NativeUnitCommands& Process();

	private:
		enum class Action : u8
		{
			PressGrouping,
			FireMenuItem,
			ReleaseGrouping,
			PressShift,
			ReleaseShift,
			Pause,
		};

		struct Frame
		{
			u32 entries = 0;
			u32 count = 0;
			u32 menu = 0;
			bool card_shown = false;
		};

		struct Command
		{
			std::vector<Action> actions;
			u32 hotkey = 0;
		};

		// Keys pressed faster than the guest takes them.
		static constexpr size_t MostWaiting = 8;

		bool Begin(std::initializer_list<Action> actions, u32 hotkey);
		void Drop();
		// False when the rest of the sequence must not run.
		bool Run(Action action, u32 hotkey, const Frame& frame, const Guest& guest, bool* queued);

		std::mutex m_mutex;
		std::deque<Command> m_waiting;
		// Of the first one's actions.
		size_t m_next = 0;
	};
} // namespace AVPE
