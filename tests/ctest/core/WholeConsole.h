// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "common/Pcsx2Defs.h"

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

// Starts the console as the program does. What it shows is made whole and handed over, but to no window where TestWindow opened none. Once in a process: it needs one of its own.
//
// AVPE_TEST_RESOURCES names a folder with PCSX2's resources and firmware/OpenPS2BIOS.bin in it.
class WholeConsole
{
public:
	struct Run
	{
		std::string disc; // none where it is empty
		std::filesystem::path folder; // of the console's data
		bool on_graphics_card = false; // else drawn in software, the same on every computer
		float scale = 1.0f; // of the PS2's resolution, on the graphics card
		float speed = 10.0f; // the most, 1 for the PS2's own
		bool as_the_player_has_it = false; // the filter, the smooth edges and the finer textures
		std::function<void()> prepare; // with the settings in place, before the start
		std::function<bool(u32 frame)> on_frame; // on the console's thread, from 1 on; false ends the run
		std::function<void()> at_end; // while the console still stands
	};

	static const char* Resources();
	// Says why it failed, or nothing.
	static std::string Play(const Run& run);

	// What the console and the program wrote to the log.
	static bool Said(std::string_view words);
	// Of the picture shown next as a window gets it, with all that is drawn over the game, into this file.
	static void TakePicture(const std::filesystem::path& file);
};
