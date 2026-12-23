// AVPE-owned persistence setup for the PCSX2 core.
#pragma once

#include "common/Pcsx2Defs.h"

#include <string>

namespace AVPE::Settings
{
	bool Initialize(const std::string& data_path);
	// The game finds a card it can save to from its first look.
	void PrepareSaves();
	// Takes over the saves on a memory card image the player names.
	bool ImportCard(const std::string& card);
	void Shutdown();
	void Save();

	// The window mode of the last run; fullscreen before the first.
	bool StartsFullscreen();
	void SetStartsFullscreen(bool fullscreen);

	// Emulation thread. Draws the guest at a resolution that fills a surface this high.
	void FitResolution(u32 surface_height);
} // namespace AVPE::Settings
