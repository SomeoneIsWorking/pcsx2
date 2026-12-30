// Where the player's saves, settings and files of this port live. Fork-local.

#include "AVPE/PlayerDataFolder.h"

#include "AVPE/NativeConfig.h"
#include "CVS2/GameIdentity.h"
#include "common/Path.h"

namespace AVPE::PlayerDataFolder
{
	namespace
	{
		// Empty when it is not a whole path.
		std::string Folder(const Environment& environment, const char* const name)
		{
			const char* const value = environment(name);
			return value != nullptr && Path::IsAbsolute(value) ? value : "";
		}
	} // namespace

	std::string Find()
	{
		return Find(NativeConfig::HostVariable);
	}

	std::string Find(const Environment& environment)
	{
		const auto folder = [&environment](const char* const name) { return Folder(environment, name); };
		// RecompLauncher keeps everything a game writes in a folder of its own.
		if (std::string given = folder("RECOMPLAUNCHER_DATA"); !given.empty())
			return given;

#if defined(_WIN32)
		const std::string programs = folder("LOCALAPPDATA");
		return programs.empty() ? programs : Path::Combine(programs, CVS2::GameIdentity::Folder);
#else
		const std::string home = folder("HOME");
#if defined(__APPLE__)
		return home.empty() ? home : Path::Combine(Path::Combine(home, "Library/Application Support"), CVS2::GameIdentity::Folder);
#else
		if (const std::string shared = folder("XDG_DATA_HOME"); !shared.empty())
			return Path::Combine(shared, CVS2::GameIdentity::Folder);
		return home.empty() ? home : Path::Combine(Path::Combine(home, ".local/share"), CVS2::GameIdentity::Folder);
#endif
#endif
	}

	std::string FindCache()
	{
#if !defined(_WIN32)
		const auto folder = [](const char* const name) { return Folder(NativeConfig::HostVariable, name); };
		if (folder("RECOMPLAUNCHER_DATA").empty())
		{
			const std::string home = folder("HOME");
#if defined(__APPLE__)
			if (!home.empty())
				return Path::Combine(Path::Combine(home, "Library/Caches"), CVS2::GameIdentity::Folder);
#else
			if (const std::string shared = folder("XDG_CACHE_HOME"); !shared.empty())
				return Path::Combine(shared, CVS2::GameIdentity::Folder);
			if (!home.empty())
				return Path::Combine(Path::Combine(home, ".cache"), CVS2::GameIdentity::Folder);
#endif
		}
#endif
		// Windows has no folder for it, and a launcher's is one for everything.
		const std::string data = Find();
		return data.empty() ? data : Path::Combine(data, "cache");
	}
} // namespace AVPE::PlayerDataFolder
