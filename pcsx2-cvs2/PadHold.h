// Buttons the control channel holds down on the console's controllers for some frames.
#pragma once

#include "common/Pcsx2Defs.h"

#include <functional>
#include <optional>
#include <string_view>
#include <vector>

namespace CVS2
{
	// The game's thread.
	class PadHold final
	{
	public:
		// The controller's button of this name, as "cross" or "left".
		static std::optional<u32> ButtonNamed(std::string_view name);

		// Player 0 or 1.
		void Press(u32 player, u32 button, u32 frames);
		// Whatever takes 1 for pressed and 0 for let go.
		void Hold(std::function<void(float)> set, u32 frames);
		void Step();
		bool IsIdle() const { return m_held.empty(); }

	private:
		struct Held
		{
			std::function<void(float)> set;
			u32 frames;
		};
		std::vector<Held> m_held;
	};
} // namespace CVS2
