// AVPE product-host mouse policy. Fork-local; not for upstream PCSX2.

#include "pcsx2-avpe/HostPointerInput.h"

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativePromptPlacement.h"
#include "AVPE/NativeUnitCommands.h"

#include <lucent/log.h>

#include <cmath>
#include <utility>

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
				case PromptKey::Kind::Special:
				{
					NativeMenuInput::Result result;
					// Refused only while an earlier command still runs.
					NativeUnitCommands::Process().UseSpecial();
					result.status = NativeMenuInput::Status::Success;
					return result;
				}
				case PromptKey::Kind::Command:
					break;
			}
			return NativeMenuInput::ActivateItem(prompt.item);
		}

		bool ActivatePromptAt(const float x, const float y)
		{
			const std::optional<PromptRect> prompt = NativePromptPlacement::Process().Capture().PromptAt(x, y);
			if (!prompt.has_value())
			{
				return false;
			}
			if (NativeItemPointer::ArmPlacedOrder(prompt->item))
				return true;
			const NativeMenuInput::Result result = ActivatePrompt(*prompt);
			if (!result.Succeeded())
			{
				lucent::warn("avpe-host-input", "prompted item {:08x} refused a click: {}", prompt->item, result.error);
			}
			return true;
		}
	} // namespace

	HostPointerInput::Guest HostPointerInput::Guest::Live()
	{
		return {
			.inspect_menu = [] { return NativeMenuInput::Inspect(); },
			.menu_action = [](const NativeMenuInput::Action action) { return NativeMenuInput::Apply(action); },
			.activate_prompt = &ActivatePromptAt,
			.point_item = &NativeItemPointer::Point,
			.click_hud = &NativeItemPointer::ClickHud,
			.place_order = [] { return NativeUnitCommands::Process().PlaceArmed(); },
			.drop_order = [] { return NativeUnitCommands::Process().Disarm(); },
			.move_pointer = [](const float x, const float y) { return NativeInput::MoveAbsolute(x, y); },
			.button_edge = [](const NativeInput::MouseButton button, const NativeInput::ButtonEdge edge, const NativeInput::SelectionMode selection) { return NativeInput::ApplyButtonEdge(button, edge, selection); },
			.camera = [](const NativeCameraInput::Action action, const float x, const float y) { return NativeCameraInput::Apply(action, x, y); },
		};
	}

	HostPointerInput::HostPointerInput(Guest guest)
		: m_guest(std::move(guest))
	{
	}

	bool HostPointerInput::Move(const float normalized_x, const float normalized_y)
	{
		m_position = Position{normalized_x, normalized_y};
		m_mission_position.reset();
		const NativeMenuInput::Result menu = m_guest.inspect_menu();
		if (menu.Succeeded())
		{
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
		if (result.Succeeded())
		{
			m_mission_position = Position{normalized_x, normalized_y};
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

	bool HostPointerInput::Press(const Button button)
	{
		if (m_menu_buttons.contains(button) || m_item_buttons.contains(button) ||
			m_gameplay_buttons.contains(button) || m_minimap_buttons.contains(button))
		{
			return true;
		}
		if (button == Button::Primary && m_position.has_value() && m_guest.activate_prompt(m_position->x, m_position->y))
		{
			m_item_buttons.insert(button);
			return true;
		}
		const NativeMenuInput::Result menu = m_guest.inspect_menu();
		if (menu.Succeeded())
		{
			m_menu_buttons.insert(button);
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
		if (button == Button::Primary ? m_guest.place_order() : m_guest.drop_order())
		{
			m_item_buttons.insert(button);
			return true;
		}
		const NativeInput::ButtonResult result = m_guest.button_edge(NativeButtonFor(button), NativeInput::ButtonEdge::Press, NativeInput::SelectionMode::Replace);
		if (result.Succeeded())
		{
			m_gameplay_buttons.insert(button);
			return true;
		}
		if (result.status == NativeInput::Status::PointerUnavailable)
		{
			// No menu and no mission: a film or the attract demo, which a click ends as Enter does.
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
			menu.menu_vtable == Symbol::__vt__15GPressStartMenu ||
			menu.menu_vtable == Symbol::__vt__23GPressKeyToContinueMenu)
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

	bool HostPointerInput::DoubleClick(const Button button)
	{
		// A menu item already activated on the first click; in a mission the guest times the
		// second click itself.
		if (m_guest.inspect_menu().status == NativeMenuInput::Status::MenuUnavailable)
		{
			return Press(button);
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
		const NativeCameraInput::Result result = m_guest.camera(NativeCameraInput::Action::Zoom, steps, 0.0f);
		if (result.Succeeded())
		{
			return true;
		}
		if (result.status == NativeCameraInput::Status::CameraUnavailable)
		{
			return false;
		}
		lucent::warn("avpe-host-input", "native camera zoom refused: {}", result.error);
		return true;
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
	}

	void HostPointerInput::Tick()
	{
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
		if (!m_mission_position.has_value())
		{
			return;
		}
		const auto axis = [](const float value) {
			return value <= EdgeBand ? -1.0f : value >= 1.0f - EdgeBand ? 1.0f :
			                                                              0.0f;
		};
		const float x = axis(m_mission_position->x);
		const float y = axis(m_mission_position->y);
		if ((x == 0.0f && y == 0.0f) ||
			m_guest.inspect_menu().status != NativeMenuInput::Status::MenuUnavailable)
		{
			return;
		}
		const NativeCameraInput::Result result = m_guest.camera(NativeCameraInput::Action::Move, x, y);
		if (!result.Succeeded() && result.status != NativeCameraInput::Status::CameraUnavailable)
		{
			lucent::warn("avpe-host-input", "edge scroll refused: {}", result.error);
		}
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
