// The guest calls each mouse edge makes. Fork-local.

#pragma once

#include "AVPE/EECallShuttle.h"
#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeInput.h"
#include "AVPE/NativeInputCallbacks.h"

#include <array>
#include <vector>

namespace AVPE
{
	// Left is the pointer's own mouse handlers; Shift and Ctrl change only how the release
	// selects. Right is the pad's Circle on the DWIM button the game registers for what the
	// cursor is over: GDwimMenuButton (attack, pick up, enter, ...) or GMoveDwimMenuButton on
	// open ground. Selection and unit sounds wait on SIF, so the calls must run deferred.
	class NativeMouseButtons final
	{
	public:
		static inline constexpr u32 PressMousePrimaryFunction = Symbol::Input_PressMouse1__11GAvPPointerFP10CInputData;
		static inline constexpr u32 ReleaseMousePrimaryFunction = Symbol::Input_ReleaseMouse1__11GAvPPointerFP10CInputData;
		static inline constexpr u32 SelectChangingFunction = Symbol::SelectChanging__11GAvPPointerFbb;
		static inline constexpr u32 DoubleClickSelectChangingFunction = Symbol::DoubleClickSelectChanging__11GAvPPointerFv;
		static inline constexpr u32 InGameMenuRefreshFunction = Symbol::Refresh__11GInGameMenuFv;
		static inline constexpr u32 InGameMenuSingleton = Symbol::pThe__11GInGameMenu;
		static inline constexpr u32 DwimButtonVtable = Symbol::__vt__15GDwimMenuButton;
		static inline constexpr u32 MoveDwimButtonVtable = Symbol::__vt__19GMoveDwimMenuButton;
		static inline constexpr u32 MoveDwimFocusKeyActivate = Symbol::FocusKeyActivate__19GMoveDwimMenuButtonFP10CInputData;
		static inline constexpr u32 MoveDwimHotKeyActivate = Symbol::HotKeyActivate__19GMoveDwimMenuButtonFP10CInputData;

		struct Frame
		{
			u32 pointer = 0;
			u32 in_game_menu = 0;
			NativeInputCallbacks::Registry registry;
			// NativeUnitCommands::ContextCommand, for when no context button is registered.
			u32 context_command = 0;
		};

		// The calls this edge makes, in order; empty when it does nothing.
		std::vector<EECallShuttle::Request> Calls(NativeInput::MouseButton button, NativeInput::ButtonEdge edge,
			NativeInput::SelectionMode mode, const Frame& frame, const NativeInputCallbacks::Access& read);
		void Reset();

		static NativeMouseButtons& Process();

	private:
		struct ContextButton
		{
			u32 vtable = 0;
			u32 focus = 0;
			u32 hot = 0;
		};

		static constexpr std::array<ContextButton, 2> ContextButtons{{
			{DwimButtonVtable, NativeInputCallbacks::MenuItemFocusKeyActivate, NativeInputCallbacks::MenuItemHotKeyActivate},
			{MoveDwimButtonVtable, MoveDwimFocusKeyActivate, MoveDwimHotKeyActivate},
		}};

		// The context button whose focus key the last right press ran; its hotkey ends the click.
		const ContextButton* m_focused = nullptr;
		// The last right press found only the order card's stand-in for one.
		bool m_command_pressed = false;
	};
} // namespace AVPE
