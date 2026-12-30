// Buttons the control channel holds down on the console's controllers for some frames.
#include "pcsx2-cvs2/PadHold.h"

#include "pcsx2/SIO/Pad/Pad.h"
#include "pcsx2/SIO/Pad/PadDualshock2.h"

#include <array>
#include <utility>

namespace CVS2
{
	using Button = PadDualshock2::Inputs;

	static constexpr std::array<std::pair<std::string_view, Button>, 14> Buttons{{
		{"up", Button::PAD_UP},
		{"right", Button::PAD_RIGHT},
		{"down", Button::PAD_DOWN},
		{"left", Button::PAD_LEFT},
		{"triangle", Button::PAD_TRIANGLE},
		{"circle", Button::PAD_CIRCLE},
		{"cross", Button::PAD_CROSS},
		{"square", Button::PAD_SQUARE},
		{"select", Button::PAD_SELECT},
		{"start", Button::PAD_START},
		{"l1", Button::PAD_L1},
		{"l2", Button::PAD_L2},
		{"r1", Button::PAD_R1},
		{"r2", Button::PAD_R2},
	}};

	std::optional<u32> PadHold::ButtonNamed(const std::string_view name)
	{
		for (const auto& [known, button] : Buttons)
		{
			if (known == name)
				return button;
		}
		return std::nullopt;
	}

	void PadHold::Press(const u32 player, const u32 button, const u32 frames)
	{
		Pad::SetControllerState(player, button, 1.0f);
		m_held.push_back({player, button, frames});
	}

	void PadHold::Step()
	{
		std::erase_if(m_held, [](Held& held) {
			if (held.frames-- > 0)
				return false;
			Pad::SetControllerState(held.player, held.button, 0.0f);
			return true;
		});
	}
} // namespace CVS2
