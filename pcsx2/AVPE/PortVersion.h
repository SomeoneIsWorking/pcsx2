// The version of the port, not of the emulator below it. Fork-local.

#pragma once

#include <string_view>

namespace AVPE
{
	// As the port's release has it, "0.5.0": from its pyproject.toml, by way of the build.
	std::string_view PortVersion();
} // namespace AVPE
