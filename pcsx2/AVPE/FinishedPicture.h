// A copy of the picture that the window is given, with all that is drawn over the game. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <atomic>
#include <functional>
#include <vector>

namespace AVPE
{
	// For the tests: the core's own pictures are taken before anything is drawn over the game, so a fault there would show to a player only.
	class FinishedPicture final
	{
	public:
		struct Picture
		{
			u32 width, height;
			std::vector<u32> pixels; // red lowest
		};
		using Taker = std::function<void(Picture)>;

		// Before the graphics start: the window's images can be read from then on, which a program that does not ask for it is spared.
		void Allow() { m_allowed.store(true, std::memory_order_relaxed); }
		bool IsAllowed() const { return m_allowed.load(std::memory_order_relaxed); }

		// GS thread, all of these. The taker gets the next picture that is shown.
		void Ask(Taker taker) { m_takers.push_back(std::move(taker)); }
		void Forget() { m_takers.clear(); }
		bool IsAsked() const { return !m_takers.empty(); }
		void Give(const u8* rows, u32 pitch, u32 width, u32 height, bool blue_lowest);

		static FinishedPicture& Process();

	private:
		std::atomic_bool m_allowed{false};
		std::vector<Taker> m_takers;
	};
} // namespace AVPE
