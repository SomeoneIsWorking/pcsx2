// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "common/Pcsx2Defs.h"

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

// Starts the console as the program does, without a window, in the software renderer. Once in a process: it needs one of its own.
//
// AVPE_TEST_RESOURCES names a folder with PCSX2's resources and firmware/OpenPS2BIOS.bin in it.
class WholeConsole
{
public:
	struct Run
	{
		std::string disc; // none where it is empty
		std::filesystem::path folder; // of the console's data
		std::function<void()> prepare; // with the settings in place, before the start
		std::function<bool(u32 frame)> on_frame; // on the console's thread, from 1 on; false ends the run
		std::function<void()> at_end; // while the console still stands
	};

	static const char* Resources();
	// Says why it failed, or nothing.
	static std::string Play(const Run& run);

	// What the console and the program wrote to the log.
	static bool Said(std::string_view words);
	// Of the picture shown next, into this file.
	static void TakePicture(const std::filesystem::path& file);
};
