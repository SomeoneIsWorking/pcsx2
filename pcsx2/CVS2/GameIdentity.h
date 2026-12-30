// The one edition of the disc this port runs. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

namespace CVS2::GameIdentity
{
	inline constexpr const char* Edition = "Capcom vs. SNK 2: Mark of the Millennium 2001 (USA)";
	inline constexpr const char* Serial = "SLUS-20246";
	// The emulator's own sum of the program's words.
	inline constexpr u32 ProgramSum = 0x15149318;
	// The player's data, in the system's folder for such.
	inline constexpr const char* Folder = "CVS2";
} // namespace CVS2::GameIdentity
