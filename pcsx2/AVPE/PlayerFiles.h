// The files only the player can bring: the game's disc and the console's BIOS. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <string>
#include <string_view>

class Error;

namespace AVPE::PlayerFiles
{
	enum class Kind : u8
	{
		Neither,
		Disc,
		Bios,
	};

	struct Judgement
	{
		Kind kind = Kind::Neither;
		// Why it is neither, in words for the player.
		std::string reason;
	};

	// Goes by what the file holds, never by its name. Not while a game runs: it opens the disc drive.
	Judgement Judge(const std::string& path);

	// Empty for the disc this port runs.
	std::string WhyNotTheDisc(std::string_view serial, u32 program_sum);

	// The player's copy of the BIOS stays as it is; the console's clock and settings are written beside ours.
	bool KeepBios(const std::string& source, const std::string& folder, std::string* name, Error* error);
} // namespace AVPE::PlayerFiles
