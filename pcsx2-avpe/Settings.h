// AVPE-owned persistence setup for the PCSX2 core.
#pragma once

#include "common/Pcsx2Defs.h"

#include <string>

namespace AVPE::Settings
{
	// An empty path is the player's own data folder.
	// The BIOS is a developer's, to compare with; empty is the port's own console ROM.
	bool Initialize(const std::string& data_path, const std::string& bios);
	// The disc the player chose; it stays where it is.
	std::string Disc();
	void KeepDisc(const std::string& path);
	// The game finds a card it can save to from its first look.
	void PrepareSaves();
	// Takes over the saves on a memory card image the player names.
	bool ImportCard(const std::string& card);
	void Shutdown();
	void Save();

	// Emulation thread. Draws the guest at a resolution that covers a surface of this size, unless the player chose one.
	void FitResolution(u32 surface_width, u32 surface_height);
} // namespace AVPE::Settings
