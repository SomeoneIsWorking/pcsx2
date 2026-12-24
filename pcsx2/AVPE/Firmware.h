// The console ROM this port runs on: its own, built from OpenPS2BIOS. Fork-local.

#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace AVPE::Firmware
{
	// Below the resources folder.
	inline constexpr const char* BuiltIn = "firmware/OpenPS2BIOS.bin";

	// Before a game starts. The console's clock and settings are kept beside the second path, under its name.
	void Use(std::string rom, std::string state);

	// Empty where nothing was chosen: PCSX2's own front end, which looks for a BIOS itself.
	const std::string& Rom();
	const std::string& State();

	// Takes a line the console printed. A service the ROM lacks, or a stop, goes to the log by its name.
	void Hear(std::string_view line);
	std::optional<std::string> ComplaintIn(std::string_view line);
} // namespace AVPE::Firmware
