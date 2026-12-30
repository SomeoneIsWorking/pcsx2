// The port's settings on top of the PCSX2 core's.
#pragma once

#include "common/Pcsx2Defs.h"

#include <string>

namespace CVS2::Settings
{
	// An empty path is the player's own data folder.
	// The BIOS is a developer's, to compare with; empty is the port's own console ROM.
	bool Initialize(const std::string& data_path, const std::string& bios);
	void Shutdown();
	// For what can be made again from this disc. `data_path` as above.
	std::string CacheFolder(const std::string& data_path);
	void Save();

	// Emulation thread. Draws the game at a resolution that covers a surface of this size.
	void FitResolution(u32 surface_width, u32 surface_height);
	// Emulation thread. For the next start.
	void KeepFullscreen(bool fullscreen);
} // namespace CVS2::Settings
