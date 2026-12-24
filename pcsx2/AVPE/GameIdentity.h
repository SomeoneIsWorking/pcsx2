// The one edition of the disc this port runs. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

namespace AVPE::GameIdentity
{
	inline constexpr const char* Edition = "Aliens Versus Predator: Extinction (USA)";
	inline constexpr const char* Serial = "SLUS-20147";
	// The emulator's own sum of the program's words.
	inline constexpr u32 ProgramSum = 0x64DA78A3;

	// What a player can check a copy with: the disc as one file of 2352-byte sectors, and the game's program on it.
	inline constexpr u32 ImageCrc32 = 0x466A3F61;
	inline constexpr u32 ImageBytes = 632509248;
	inline constexpr const char* ProgramName = "SLUS_201.47";
	inline constexpr u32 ProgramCrc32 = 0x969C7BEA;
} // namespace AVPE::GameIdentity
