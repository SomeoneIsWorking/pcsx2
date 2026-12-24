// Where the player's saves, settings and files of this port live. Fork-local.

#include "AVPE/PlayerDataFolder.h"

#include "AVPE/NativeConfig.h"
#include "common/Path.h"

namespace AVPE::PlayerDataFolder
{
	std::string Find()
	{
		return Find(NativeConfig::HostVariable);
	}

	std::string Find(const Environment& environment)
	{
		const auto folder = [&environment](const char* const name) -> std::string {
			const char* const value = environment(name);
			return value != nullptr && Path::IsAbsolute(value) ? value : "";
		};
		// RecompLauncher keeps everything a game writes in a folder of its own.
		if (std::string given = folder("RECOMPLAUNCHER_DATA"); !given.empty())
			return given;

#if defined(_WIN32)
		const std::string programs = folder("LOCALAPPDATA");
		return programs.empty() ? programs : Path::Combine(programs, "AVPE");
#else
		const std::string home = folder("HOME");
#if defined(__APPLE__)
		return home.empty() ? home : Path::Combine(home, "Library/Application Support/AVPE");
#else
		if (const std::string shared = folder("XDG_DATA_HOME"); !shared.empty())
			return Path::Combine(shared, "AVPE");
		return home.empty() ? home : Path::Combine(home, ".local/share/AVPE");
#endif
#endif
	}
} // namespace AVPE::PlayerDataFolder
