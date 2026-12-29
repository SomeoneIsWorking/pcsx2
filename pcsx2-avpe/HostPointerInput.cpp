// AVPE product-host mouse policy. Fork-local; not for upstream PCSX2.

#include "pcsx2-avpe/HostPointerInput.h"

#include "AVPE/ControlsPage.h"
#include "AVPE/SettingsPage.h"
#include "AVPE/GuestSymbols.h"
#include "AVPE/MissionHud.h"
#include "AVPE/NativeWideView.h"
#include "AVPE/NativeDrawnItems.h"
#include "AVPE/NativePromptPlacement.h"
#include "AVPE/NativeCameraOrbit.h"
#include "AVPE/PlayerSettings.h"

#include <lucent/log.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>
#include <vector>

namespace AVPE
{
	namespace
	{
		NativeInput::MouseButton NativeButtonFor(const HostPointerInput::Button button)
		{
			return button == HostPointerInput::Button::Primary ? NativeInput::MouseButton::Primary :
			                                                     NativeInput::MouseButton::Secondary;
		}

		// As the prompt's key does: Enter and Esc act on the menu, a letter on its own item.
		NativeMenuInput::Result ActivatePrompt(const PromptRect& prompt)
		{
			switch (prompt.key.kind)
			{
				case PromptKey::Kind::Confirm:
					return NativeMenuInput::Apply(NativeMenuInput::Action::Activate);
				case PromptKey::Kind::Back:
					return NativeMenuInput::Apply(NativeMenuInput::Action::Cancel);
				case PromptKey::Kind::Command:
					break;
			}
			return NativeMenuInput::ActivateItem(prompt.item);
		}

		// On its key or on the word that goes with it.
		std::optional<PromptRect> PromptUnder(const PromptFrame& frame, const float x, const float y)
		{
			if (const std::optional<PromptRect> prompt = frame.PromptAt(x, y))
			{
				return prompt;
			}
			std::vector<u32> items;
			std::ranges::transform(frame.prompts, std::back_inserter(items), &PromptRect::item);
			const auto prompt = std::ranges::find(frame.prompts, NativeDrawnItems::Process().ItemAt(items, x, y), &PromptRect::item);
			return prompt == frame.prompts.end() ? std::nullopt : std::optional(*prompt);
		}

		bool ActivatePromptAt(const float x, const float y)
		{
			const std::optional<PromptRect> prompt = PromptUnder(NativePromptPlacement::Process().Capture(), x, y);
			if (!prompt.has_value())
			{
				return false;
			}
			const NativeMenuInput::Result result = ActivatePrompt(*prompt);
			if (!result.Succeeded())
			{
				lucent::warn("avpe-host-input", "prompted item {:08x} refused a click: {}", prompt->item, result.error);
			}
			return true;
		}

		// Menus, prompts and HUD items stand where the guest believes it drew them.
		NormalizedPoint Flat(const float x, const float y)
		{
			return PresentedDisplay::Flat(NormalizedPoint{x, y}, NativeWideView::Process().Narrowing());
		}
	} // namespace

	HostPointerInput::Guest HostPointerInput::Guest::Live()
	{
		return {
			.inspect_menu = [] { return NativeMenuInput::Inspect(); },
			.menu_action = [](const NativeMenuInput::Action action) { return NativeMenuInput::Apply(action); },
			.activate_prompt = [](const float x, const float y) { const NormalizedPoint point = Flat(x, y); return ActivatePromptAt(point.x, point.y); },
			.point_item = [](const u32 menu, const float x, const float y) { const NormalizedPoint point = Flat(x, y); return NativeItemPointer::Point(menu, point.x, point.y); },
			.click_hud = [](const float x, const float y) { const NormalizedPoint point = Flat(x, y); return NativeItemPointer::ClickHud(point.x, point.y); },
			.point_controls = [](const NormalizedPoint point) {
				if (const std::optional<DisplayRect> display = PresentedDisplay::Process().Load())
				{
					ControlsPage::Process().Point(point, *display);
					SettingsPage::Process().Point(point, *display);
				} },
			.press_controls = [](const NormalizedPoint point) {
				const std::optional<DisplayRect> display = PresentedDisplay::Process().Load();
				return display.has_value() && (ControlsPage::Process().Press(point, *display) || SettingsPage::Process().Press(point, *display)); },
			.point_mission_hud = [](const std::optional<NormalizedPoint> point) { MissionHud::Process().Point(point); },
			.press_mission_hud = [](const bool primary, const NativeInput::SelectionMode mode) { return MissionHud::Process().Press(primary, mode); },
			.release_mission_hud = [] { MissionHud::Process().Release(); },
			.on_mission_hud = [] { return MissionHud::Process().IsUnderPointer(); },
			.in_window = [] { return !PlayerSettings::Process().IsOn(PlayerSetting::FullScreen); },
			.move_pointer = [](const float x, const float y) { return NativeInput::MoveAbsolute(x, y); },
			.button_edge = [](const NativeInput::MouseButton button, const NativeInput::ButtonEdge edge, const NativeInput::SelectionMode selection) { return NativeInput::ApplyButtonEdge(button, edge, selection); },
			.camera = [](const NativeCameraInput::Action action, const float x, const float y) { return NativeCameraInput::Apply(action, x, y); },
			.scroll = [](const float right, const float down) { NativeCameraInput::Scroll(CameraScroll::Source::Edge, right, down); },
			.zoom = [](const float steps) { NativeCameraOrbit::Process().Wheel(steps); },
			.turn = [](const float left, const float up) { NativeCameraOrbit::Process().Turn(left, up); },
			.straighten = [] { NativeCameraOrbit::Process().Straighten(); },
		};
	}

	HostPointerInput::HostPointerInput(Guest guest)
		: m_guest(std::move(guest))
	{
	}

	bool HostPointerInput::Move(const float normalized_x, const float normalized_y)
	{
		m_position = Position{normalized_x, normalized_y};
		if (m_context_ticks > 0)
		{
			// The order goes to where the click was.
			m_moved_on = true;
			return true;
		}
		m_guest.point_controls(NormalizedPoint{normalized_x, normalized_y});
		m_guest.point_mission_hud(NormalizedPoint{normalized_x, normalized_y});
		m_mission_position.reset();
		const NativeMenuInput::Result menu = m_guest.inspect_menu();
		if (menu.Succeeded())
		{
			m_turning.reset();
			if (menu.source == NativeMenuInput::Source::CallbackRegistry)
			{
				m_guest.point_item(menu.menu, normalized_x, normalized_y);
			}
			return true;
		}
		if (menu.status != NativeMenuInput::Status::MenuUnavailable)
		{
			lucent::warn("avpe-host-input", "native menu state refused pointer move: {}", menu.error);
			return true;
		}

		const NativeInput::Result result = m_guest.move_pointer(normalized_x, normalized_y);
		if (m_turning.has_value())
		{
			// The edges do not scroll meanwhile.
			TurnTo({normalized_x, normalized_y});
			return true;
		}
		if (result.Succeeded())
		{
			m_mission_position = Position{normalized_x, normalized_y};
			if (std::exchange(m_guest_pointer, result.pointer) != result.pointer || m_guest_position.x != normalized_x || m_guest_position.y != normalized_y)
				m_rested_ticks = 0;
			m_guest_position = *m_mission_position;
			if (m_minimap_buttons.contains(Button::Primary))
			{
				JumpToMinimapPointer();
			}
			return true;
		}
		if (result.status == NativeInput::Status::PointerUnavailable)
		{
			return false;
		}
		lucent::warn("avpe-host-input", "native gameplay pointer move refused: {}", result.error);
		return true;
	}

	bool HostPointerInput::Press(const Button button, const NativeInput::SelectionMode selection)
	{
		if (m_menu_buttons.contains(button) || m_item_buttons.contains(button) ||
			m_gameplay_buttons.contains(button) || m_minimap_buttons.contains(button))
		{
			return true;
		}
		if (m_context_ticks > 0)
			EndContextWait();
		if (button == Button::Primary && m_position.has_value() && m_guest.activate_prompt(m_position->x, m_position->y))
		{
			m_item_buttons.insert(button);
			return true;
		}
		if (button == Button::Primary && m_position.has_value() && m_guest.press_controls({m_position->x, m_position->y}))
		{
			m_item_buttons.insert(button);
			return true;
		}
		const NativeMenuInput::Result menu = m_guest.inspect_menu();
		if (menu.Succeeded())
		{
			m_menu_buttons.insert(button);
			// A click on its prompt was taken above.
			if (menu.InterruptsPlay())
				return true;
			if (button == Button::Secondary)
			{
				ApplyMenuAction(NativeMenuInput::Action::Cancel);
				return true;
			}
			ClickMenu(menu);
			return true;
		}
		if (menu.status != NativeMenuInput::Status::MenuUnavailable)
		{
			lucent::warn("avpe-host-input", "native menu state refused pointer press: {}", menu.error);
			return true;
		}

		// The guest has a new pointer after the intro and after a load, and does not know yet where this one is.
		if (m_position.has_value())
		{
			const Position position = *m_position;
			Move(position.x, position.y);
		}
		if (m_guest.press_mission_hud(button == Button::Primary, selection))
		{
			m_item_buttons.insert(button);
			return true;
		}
		if (button == Button::Primary && JumpToMinimapPointer())
		{
			m_minimap_buttons.insert(button);
			return true;
		}
		if (button == Button::Primary && ClickHud())
		{
			m_item_buttons.insert(button);
			return true;
		}
		if (button == Button::Secondary)
		{
			m_context_ticks = ContextTicks - m_rested_ticks;
			m_context_released = false;
			m_gameplay_buttons.insert(button);
			if (m_context_ticks <= 0)
				return PressWorld(button);
			return true;
		}
		return PressWorld(button);
	}

	bool HostPointerInput::PressWorld(const Button button)
	{
		m_gameplay_buttons.erase(button);
		const NativeInput::ButtonResult result = m_guest.button_edge(NativeButtonFor(button), NativeInput::ButtonEdge::Press, NativeInput::SelectionMode::Replace);
		if (result.Succeeded())
		{
			m_gameplay_buttons.insert(button);
			return true;
		}
		if (result.status == NativeInput::Status::PointerUnavailable)
		{
			// No menu and no mission: a film, the attract demo or a mission's intro, which a click ends as Enter does.
			if (button == Button::Primary)
			{
				m_guest.menu_action(NativeMenuInput::Action::Activate);
			}
			return true;
		}
		lucent::warn("avpe-host-input", "native gameplay pointer press refused: {}", result.error);
		return true;
	}

	bool HostPointerInput::ClickHud()
	{
		if (!m_position.has_value())
		{
			return false;
		}
		const NativeItemPointer::Result result = m_guest.click_hud(m_position->x, m_position->y);
		if (result.status != NativeItemPointer::Status::Success && result.item != 0)
		{
			lucent::warn("avpe-host-input", "HUD item {:08x} refused a click: {}", result.item, result.error);
		}
		return result.item != 0;
	}

	void HostPointerInput::ClickMenu(const NativeMenuInput::Result& menu)
	{
		// These only wait for the player to go on.
		if (menu.source != NativeMenuInput::Source::CallbackRegistry ||
			menu.menu_vtable == Symbol::__vt__15GPressStartMenu)
		{
			ApplyMenuAction(NativeMenuInput::Action::Activate);
			return;
		}
		m_menu_click_ticks = MenuClickTicks;
		if (!FinishMenuClick(menu.menu) && menu.before.object == 0)
		{
			// Nothing to choose from: a message that waits for Enter.
			ApplyMenuAction(NativeMenuInput::Action::Activate);
		}
	}

	bool HostPointerInput::FinishMenuClick(const u32 menu)
	{
		--m_menu_click_ticks;
		const NativeItemPointer::Result result =
			m_position.has_value() ? m_guest.point_item(menu, m_position->x, m_position->y) : NativeItemPointer::Result{};
		if (result.item == 0)
		{
			m_menu_click_ticks = 0;
		}
		else if (result.focused)
		{
			m_menu_click_ticks = 0;
			ApplyMenuAction(NativeMenuInput::Action::Activate);
		}
		return result.item != 0;
	}

	bool HostPointerInput::Release(const Button button, const NativeInput::SelectionMode selection)
	{
		if (button == Button::Primary)
			m_guest.release_mission_hud();
		if (m_suppressed_double_click_releases.erase(button) != 0)
		{
			return true;
		}
		if (m_menu_buttons.erase(button) != 0 || m_item_buttons.erase(button) != 0 || m_minimap_buttons.erase(button) != 0)
		{
			return true;
		}
		if (!m_gameplay_buttons.contains(button))
		{
			return false;
		}
		if (button == Button::Secondary && m_context_ticks > 0)
		{
			m_context_released = true;
			return true;
		}
		const NativeInput::ButtonResult result =
			m_guest.button_edge(NativeButtonFor(button), NativeInput::ButtonEdge::Release,
				button == Button::Primary ? selection : NativeInput::SelectionMode::Replace);
		if (result.Succeeded())
		{
			m_gameplay_buttons.erase(button);
		}
		else
		{
			lucent::warn("avpe-host-input", "native gameplay pointer release refused: {}", result.error);
		}
		return true;
	}

	bool HostPointerInput::DoubleClick(const Button button, const NativeInput::SelectionMode selection)
	{
		// A menu item already activated on the first click; in a mission the guest times the
		// second click itself.
		if (m_guest.inspect_menu().status == NativeMenuInput::Status::MenuUnavailable)
		{
			return Press(button, selection);
		}
		m_suppressed_double_click_releases.insert(button);
		return true;
	}

	bool HostPointerInput::Wheel(const float steps)
	{
		if (steps == 0.0f)
		{
			return false;
		}
		const NativeMenuInput::Result menu = m_guest.inspect_menu();
		if (menu.Succeeded())
		{
			// A touchpad sends fractions of a step; each whole one moves the focus once.
			m_menu_wheel += steps;
			for (; std::abs(m_menu_wheel) >= 1.0f; m_menu_wheel -= std::copysign(1.0f, m_menu_wheel))
			{
				ApplyMenuAction(m_menu_wheel > 0.0f ? NativeMenuInput::Action::Up : NativeMenuInput::Action::Down);
			}
			return true;
		}
		m_menu_wheel = 0.0f;
		if (menu.status != NativeMenuInput::Status::MenuUnavailable)
		{
			return true;
		}
		m_guest.zoom(steps);
		return true;
	}

	void HostPointerInput::BeginTurn()
	{
		if (!m_position.has_value() || m_guest.inspect_menu().status != NativeMenuInput::Status::MenuUnavailable)
		{
			return;
		}
		m_turning = Turning{*m_position};
		m_mission_position.reset();
	}

	void HostPointerInput::TurnTo(const Position position)
	{
		const float x = position.x - m_turning->from.x;
		const float y = position.y - m_turning->from.y;
		if (!m_turning->moved && std::hypot(x, y) < TurnDeadZone)
		{
			return;
		}
		// The ground in front follows the hand; the dead zone's few pixels are left out.
		if (m_turning->moved)
		{
			m_guest.turn(x * TurnPerWidth, y * TiltPerHeight);
		}
		m_turning = Turning{position, true};
	}

	void HostPointerInput::EndTurn()
	{
		if (!m_turning.has_value())
		{
			return;
		}
		if (!std::exchange(m_turning, std::nullopt)->moved)
		{
			m_guest.straighten();
		}
		if (m_position.has_value())
		{
			const Position position = *m_position;
			Move(position.x, position.y);
		}
	}

	void HostPointerInput::ApplyMenuAction(const NativeMenuInput::Action action)
	{
		const NativeMenuInput::Result result = m_guest.menu_action(action);
		if (!result.Succeeded() && result.shuttle_status != EECallShuttle::Status::Busy)
		{
			lucent::warn("avpe-host-input", "native menu mouse action refused: {}", result.error);
		}
	}

	void HostPointerInput::Leave()
	{
		m_position.reset();
		m_mission_position.reset();
		m_guest.point_mission_hud(std::nullopt);
	}

	void HostPointerInput::Tick()
	{
		m_rested_ticks = std::min(m_rested_ticks + 1, ContextTicks);
		if (m_context_ticks == 1)
			EndContextWait();
		else if (m_context_ticks > 0)
			m_context_ticks--;
		if (m_menu_click_ticks > 0)
		{
			const NativeMenuInput::Result menu = m_guest.inspect_menu();
			if (menu.Succeeded())
			{
				FinishMenuClick(menu.menu);
			}
			else
			{
				m_menu_click_ticks = 0;
			}
			return;
		}
		ScrollAtEdge();
	}

	void HostPointerInput::EndContextWait()
	{
		m_context_ticks = 0;
		PressWorld(Button::Secondary);
		if (std::exchange(m_context_released, false))
			Release(Button::Secondary, NativeInput::SelectionMode::Replace);
		if (std::exchange(m_moved_on, false) && m_position.has_value())
		{
			const Position position = *m_position;
			Move(position.x, position.y);
		}
	}

	void HostPointerInput::ScrollAtEdge()
	{
		if (!m_mission_position.has_value())
		{
			m_guest.scroll(0.0f, 0.0f);
			return;
		}
		const bool wide = m_guest.in_window() && !m_gameplay_buttons.contains(Button::Primary);
		const float band = m_guest.on_mission_hud() ? (wide ? WindowHudEdgeBand : HudEdgeBand) : wide ? WindowEdgeBand :
		                                                                                                EdgeBand;
		const auto axis = [band](const float value) {
			return value <= band ? -1.0f : value >= 1.0f - band ? 1.0f :
			                                                      0.0f;
		};
		const float x = axis(m_mission_position->x);
		const float y = axis(m_mission_position->y);
		if ((x == 0.0f && y == 0.0f) ||
			m_guest.inspect_menu().status != NativeMenuInput::Status::MenuUnavailable)
		{
			m_guest.scroll(0.0f, 0.0f);
			return;
		}
		m_guest.scroll(x, y);
	}

	bool HostPointerInput::JumpToMinimapPointer()
	{
		const NativeCameraInput::Result result = m_guest.camera(NativeCameraInput::Action::Jump, 0.0f, 0.0f);
		if (result.Succeeded())
		{
			return true;
		}
		if (result.status != NativeCameraInput::Status::OffMinimap &&
			result.status != NativeCameraInput::Status::CameraUnavailable)
		{
			lucent::warn("avpe-host-input", "minimap jump refused: {}", result.error);
		}
		return false;
	}
} // namespace AVPE
