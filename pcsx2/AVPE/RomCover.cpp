// Keeps the console ROM's own picture from the player. Fork-local.

#include "AVPE/RomCover.h"

#include "MTGS.h"

#include "common/Console.h"

#include <utility>

namespace AVPE
{
	void RomCover::Use(std::function<void()> on_no_game)
	{
		m_on_no_game = std::move(on_no_game);
		m_game_ran = false;
		m_dark.store(true, std::memory_order_relaxed);
	}

	void RomCover::Frame(const bool game_runs)
	{
		if (!game_runs || m_game_ran)
			return;
		m_game_ran = true;
		// In its place between the pictures, which the graphics' thread shows a little later.
		MTGS::RunOnGSThread([this] { m_dark.store(false, std::memory_order_relaxed); });
	}

	void RomCover::Hear(const std::string_view line)
	{
		if (!m_on_no_game || !IsItsOwnScreen(line))
			return;
		MTGS::RunOnGSThread([this] { m_dark.store(true, std::memory_order_relaxed); });
		// To the log file, which is all there is on Windows; the checks of the packages without the game look for it.
		Console.ErrorFmt("The console ROM found no game to start: {}", line.substr(0, line.find_last_not_of("\r\n") + 1));
		std::exchange(m_on_no_game, {})();
	}

	bool RomCover::IsItsOwnScreen(const std::string_view line)
	{
		return line.starts_with("[openbios:osd] drive ");
	}

	RomCover& RomCover::Process()
	{
		static RomCover s_process_rom_cover;
		return s_process_rom_cover;
	}
} // namespace AVPE
