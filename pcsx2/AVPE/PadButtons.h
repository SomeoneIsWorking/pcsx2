// The buttons of the controller in use, drawn as shapes. Fork-local.

#pragma once

#include "AVPE/PresentedDisplay.h"

#include "common/Pcsx2Defs.h"

#include <SDL3/SDL_gamepad.h>

#include <string_view>

struct ImDrawList;

namespace AVPE
{
	// By the original's names, in the order the game's font has their pictures.
	enum class PadButton : u8
	{
		Square,
		Circle,
		Triangle,
		Cross,
		R1,
		R2,
		L1,
		L2,
		Up,
		Down,
		Left,
		Right,
	};

	// What stands on the buttons.
	enum class PadFamily : u8
	{
		Xbox360,
		Xbox,
		PlayStation3,
		PlayStation,
		Nintendo,
	};

	class PadButtons final
	{
	public:
		static inline constexpr size_t Count = static_cast<size_t>(PadButton::Right) + 1;
		// The font's byte of the first one.
		static inline constexpr u8 FirstLetter = 0xA9;

		static PadFamily FamilyOf(SDL_GamepadType type);
		// The controller that was used last; any thread.
		static void See(SDL_GamepadType type);
		static PadFamily Family();

		// What the button that starts and pauses is called.
		static std::string_view StartName(PadFamily family);
		// Empty for a button that shows a shape.
		static std::string_view Label(PadButton button, PadFamily family);
		static void Draw(ImDrawList* draw, const DisplayRect& place, PadButton button, PadFamily family, float alpha = 1.0f);
		// Lit as a whole when it is pressed.
		static void DrawStick(ImDrawList* draw, const DisplayRect& place, bool left, bool pressed);
		// The button that starts and pauses, by its name.
		static void DrawStart(ImDrawList* draw, const DisplayRect& place, PadFamily family, float alpha = 1.0f);
	};
} // namespace AVPE
