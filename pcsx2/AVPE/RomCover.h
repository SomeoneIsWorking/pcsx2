// Keeps the console ROM's own picture from the player. Fork-local.

#pragma once

#include <atomic>
#include <functional>
#include <string_view>

namespace AVPE
{
	// The ROM shows a screen of its own where it finds no game to start. A player gets black until the game's own program runs,
	// and the front end is told, which ends the start and says why in its own words.
	class RomCover final
	{
	public:
		// Before a start. Without it all is shown, as in PCSX2's own front end and the tests.
		void Use(std::function<void()> on_no_game);
		// On the console's thread, in every frame.
		void Frame(bool game_runs);
		// The same: a line the console printed.
		void Hear(std::string_view line);
		// On the graphics' thread.
		bool IsDark() const { return m_dark.load(std::memory_order_relaxed); }

		// The first line of the ROM's own screen in which both of the console's processors had a part.
		static bool IsItsOwnScreen(std::string_view line);

		static RomCover& Process();

	private:
		std::function<void()> m_on_no_game;
		bool m_game_ran = true;
		std::atomic_bool m_dark{false};
	};
} // namespace AVPE
