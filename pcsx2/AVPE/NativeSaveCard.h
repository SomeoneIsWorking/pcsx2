// The product's own save card, ready before the game first looks at it. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <ctime>
#include <string>
#include <vector>

namespace AVPE::NativeSaveCard
{
	// The 8 MB card image the game's own Format leaves: superblock, FAT and an empty root folder.
	std::vector<u8> BuildFormatted(std::time_t created);

	// Writes a formatted card where there is none, or where one was never written to, so the
	// game never asks a PC player to format a memory card. Any other file is left alone.
	bool Prepare(const std::string& path);
} // namespace AVPE::NativeSaveCard
