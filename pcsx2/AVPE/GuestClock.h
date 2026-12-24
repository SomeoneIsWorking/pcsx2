// What the game's code costs on the PS2's clock. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

namespace AVPE
{
	// The game's code runs as fast as this PC's processor does, and is not held to what the PS2's needed for it. The PS2's
	// clock still tells when a field, a transfer or a sound is due, and goes on while the game waits for one of them. While
	// its code runs each block counts for a single cycle, so that a loop that waits comes to its end wherever it is.
	class GuestClock final
	{
	public:
		// Before the first block is translated. The player's program only: the control tests keep the PS2's own time.
		static void RunAtDeviceSpeed() { s_device_speed = true; }
		static bool IsDeviceSpeed() { return s_device_speed; }

		static inline constexpr u32 CyclesOfBlock = 1;

	private:
		static inline bool s_device_speed = false;
	};
} // namespace AVPE
