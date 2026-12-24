// Tells the one disc this port runs from anything else. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <string>
#include <string_view>

namespace AVPE::GameDisc
{
	// Why this file is not the disc the port runs, in words for the player; empty when it is. Goes by what the
	// file holds, never by its name. Not while a game runs: it opens the disc drive.
	std::string WhyNotTheDisc(const std::string& path);
	std::string WhyNotTheDisc(std::string_view serial, u32 program_sum);
} // namespace AVPE::GameDisc
