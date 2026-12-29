// AVPE product-host mouse policy. Fork-local; not for upstream PCSX2.
#pragma once

#include "AVPE/NativeCameraInput.h"
#include "AVPE/NativeInput.h"
#include "AVPE/NativeItemPointer.h"
#include "AVPE/NativeMenuInput.h"
#include "AVPE/PresentedDisplay.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <unordered_set>

namespace AVPE
{
	// Routes mouse motion, buttons and the wheel to the live AVP:E menu when one owns
	// navigation, otherwise to the mission pointer and camera.
	class HostPointerInput final
	{
	public:
		enum class Button : std::uint8_t
		{
			Primary,
			Secondary,
		};

		struct Guest
		{
			std::function<NativeMenuInput::Result()> inspect_menu;
			std::function<NativeMenuInput::Result(NativeMenuInput::Action)> menu_action;
			// Activates the prompted item whose key cap is at this point; false when there is none.
			std::function<bool(float, float)> activate_prompt;
			// Focuses the item of this menu drawn at a point.
			std::function<NativeItemPointer::Result(u32, float, float)> point_item;
			// Fires the mission HUD's item drawn at a point.
			std::function<NativeItemPointer::Result(float, float)> click_hud;
			// Tells the PC mission HUD where the cursor is; empty outside the window.
			std::function<void(NormalizedPoint)> point_controls;
			std::function<bool(NormalizedPoint)> press_controls;
			std::function<void(std::optional<NormalizedPoint>)> point_mission_hud;
			// Gives the mission HUD a primary or secondary press; false when it is not for it.
			std::function<bool(bool, NativeInput::SelectionMode)> press_mission_hud;
			std::function<void()> release_mission_hud;
			// The cursor is on the mission HUD, not on the world.
			std::function<bool()> on_mission_hud;
			// Not in full screen: the cursor does not stop at the edge.
			std::function<bool()> in_window;
			std::function<NativeInput::Result(float, float)> move_pointer;
			std::function<NativeInput::ButtonResult(NativeInput::MouseButton, NativeInput::ButtonEdge, NativeInput::SelectionMode)>
				button_edge;
			std::function<NativeCameraInput::Result(NativeCameraInput::Action, float, float)> camera;
			// To the right and down, until told otherwise; 0 stops.
			std::function<void(float, float)> scroll;
			// In wheel steps; positive goes nearer.
			std::function<void(float)> zoom;
			// In radians, to the camera's left and up.
			std::function<void(float, float)> turn;
			std::function<void()> straighten;

			static Guest Live();
		};

		explicit HostPointerInput(Guest guest = Guest::Live());

		// Coordinates are normalized to the presented guest image.
		bool Move(float normalized_x, float normalized_y);
		// Shift toggles and Ctrl selects the type: a unit's picture on the mission HUD takes the mode
		// of the press, the world that of the release.
		bool Press(Button button, NativeInput::SelectionMode selection = NativeInput::SelectionMode::Replace);
		bool Release(Button button, NativeInput::SelectionMode selection);
		bool DoubleClick(Button button, NativeInput::SelectionMode selection = NativeInput::SelectionMode::Replace);
		bool Wheel(float steps);
		// Between these the cursor turns and tilts the mission's camera; without moving, it goes back to straight.
		void BeginTurn();
		void EndTurn();
		// The cursor left the window; edge scrolling stops until it returns.
		void Leave();
		// Once a frame: a mission cursor at the screen edge scrolls the camera.
		void Tick();

		// Fraction of the presented image at each edge that scrolls: a few pixels, so that a box begun near the edge does not run away.
		static inline constexpr float EdgeBand = 0.006f;
		// Over the mission HUD only the very edge does.
		static inline constexpr float HudEdgeBand = 0.002f;
		// In a window the hand has to stop there, so while no box is drawn there is more of it.
		static inline constexpr float WindowEdgeBand = 0.02f;
		static inline constexpr float WindowHudEdgeBand = 0.006f;
		// From one side of the image to the other is once around, and from top to bottom more than the whole tilt.
		static inline constexpr float TurnPerWidth = 6.28f;
		static inline constexpr float TiltPerHeight = 1.5f;
		// A hand is never quite still in a click.
		static inline constexpr float TurnDeadZone = 0.01f;
		static inline constexpr int MenuClickTicks = 30;
		// The guest needs a frame to tell what the cursor is on now.
		static inline constexpr int ContextTicks = 2;

	private:
		void ScrollAtEdge();
		// Gives the guest a right press that waited, and then where the cursor went since.
		void EndContextWait();
		void ApplyMenuAction(NativeMenuInput::Action action);
		bool PressWorld(Button button);
		void ClickMenu(const NativeMenuInput::Result& menu);
		// Activates the clicked menu item once the guest has focused it.
		// False when the pointer is on no item.
		bool FinishMenuClick(u32 menu);
		// True when a HUD item took the click.
		bool ClickHud();
		// True when the pointer is on the minimap and the camera jumped there.
		bool JumpToMinimapPointer();

		struct Position
		{
			float x;
			float y;
		};

		struct Turning
		{
			// Where the cursor was at the last turn, or at the press.
			Position from;
			bool moved = false;
		};

		void TurnTo(Position position);

		Guest m_guest;
		std::optional<Turning> m_turning;
		// The last cursor position in the image; empty outside the window.
		std::optional<Position> m_position;
		// The last mission cursor position; empty in menus and outside the window.
		std::optional<Position> m_mission_position;
		float m_menu_wheel = 0.0f;
		// Input ticks left for a clicked menu item to take the focus.
		int m_menu_click_ticks = 0;
		// Input ticks until a right press reaches the guest, and whether it was let go meanwhile.
		int m_context_ticks = 0;
		bool m_context_released = false;
		bool m_moved_on = false;
		// Ticks since the guest got another place, or is another pointer.
		int m_rested_ticks = 0;
		u32 m_guest_pointer = 0;
		Position m_guest_position{};
		std::unordered_set<Button> m_menu_buttons;
		// Pressed on a key cap or a HUD item: the ground must not see the click.
		std::unordered_set<Button> m_item_buttons;
		std::unordered_set<Button> m_gameplay_buttons;
		// Held on the minimap: the camera follows the pointer instead of selecting.
		std::unordered_set<Button> m_minimap_buttons;
		std::unordered_set<Button> m_suppressed_double_click_releases;
	};
} // namespace AVPE
