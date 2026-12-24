// The console takes a frame's drawing list to its end before the game goes on. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"

#include "common/Pcsx2Defs.h"

#include <array>
#include <functional>

namespace AVPE
{
	// CRendAPI::EndFrame starts the transfer of a frame's drawing list and returns while it runs. The list, its window slots and
	// the matrices, points and pictures it refers to stay in memory that the game soon writes or frees again: on the PS2 the
	// transfer was long done by then. At the device's speed the game is there at once, and the drawing would read the next frame
	// or a mission that is gone. EndFrame therefore ends in the game's own wait for its transfers.
	class DrawListWait final
	{
	public:
		using WriteWord = std::function<void(u32 address, u32 word)>;

		// EE thread, before the first frame.
		static void Install(const WriteWord& write);

		// The loops of sceGsSyncPath: nothing changes in them before the console's next event.
		static constexpr bool IsWaitLoop(const u32 pc)
		{
			for (const u32 loop : WaitLoops)
			{
				if (pc == loop)
					return true;
			}
			return false;
		}

	private:
		static inline constexpr std::array<u32, 5> WaitLoops{Symbol::sceGsSyncPath_vif1_loop, Symbol::sceGsSyncPath_gif_dma_loop,
			Symbol::sceGsSyncPath_vif1_fifo_loop, Symbol::sceGsSyncPath_vu1_loop, Symbol::sceGsSyncPath_gs_path_loop};
	};
} // namespace AVPE
