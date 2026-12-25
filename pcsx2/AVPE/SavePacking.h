// The packing of the game's saves. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <span>
#include <vector>

namespace AVPE::SavePacking
{
	// A stream CBWJCompressor unpacks: the mode, then control words with sixteen words each, a literal or a repeat of
	// earlier ones.
	std::vector<u16> Pack(std::span<const u16> words);
} // namespace AVPE::SavePacking
