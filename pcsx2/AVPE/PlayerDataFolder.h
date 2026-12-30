// Where the player's saves, settings and files of this port live. Fork-local.

#pragma once

#include <functional>
#include <string>

namespace AVPE::PlayerDataFolder
{
	using Environment = std::function<const char*(const char* name)>;

	// Empty when the system names none.
	std::string Find();
	std::string Find(const Environment& environment);
	// Where files go that can be made again.
	std::string FindCache();
} // namespace AVPE::PlayerDataFolder
