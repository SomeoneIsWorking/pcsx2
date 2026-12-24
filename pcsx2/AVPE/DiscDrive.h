// The console's disc drive without the time a drive takes. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

namespace AVPE::DiscDrive
{
	// The game's files are read from the image without the drive (GameDiscFiles). Only the console ROM's first
	// reads and what a module asks of the drive itself still come here: no spin-up, no seek, no reading speed.
	// How long an event of the drive takes, from how long the console's would, both in IOP cycles.
	u32 Wait(u32 console_cycles, bool sector);
} // namespace AVPE::DiscDrive
