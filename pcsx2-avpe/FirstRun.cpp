// What the player still has to bring before the game can start.
#include "pcsx2-avpe/FirstRun.h"

#include "pcsx2-avpe/Settings.h"
#include "pcsx2-avpe/SetupScreen.h"

#include "pcsx2/AVPE/PlayerFiles.h"

#include "common/FileSystem.h"

#include <lucent/log.h>

#include <fmt/format.h>

namespace AVPE::FirstRun
{
	namespace
	{
		constexpr const char* Welcome = "Choose your copies of the game disc and a PS2 BIOS. Both can be chosen at once, or dropped here.";

		// Empty when the file is what it was named as.
		std::string WhyRefused(const std::string& path, const PlayerFiles::Kind expected)
		{
			const PlayerFiles::Judgement judged = PlayerFiles::Judge(path);
			if (judged.kind == expected)
				return {};
			if (!judged.reason.empty())
				return judged.reason;
			return path + (expected == PlayerFiles::Kind::Bios ? " is a game disc, not a PS2 BIOS." : " is a PS2 BIOS, not the game disc.");
		}
	} // namespace

	std::optional<Ready> Prepare(QApplication& application, const Named& named)
	{
		if (!named.unjudged_disc.empty())
			return Ready{.disc = named.unjudged_disc};

		SetupScreen::Wanted wanted;
		SetupScreen::Files files;
		if (!named.bios.empty())
		{
			wanted.message = WhyRefused(named.bios, PlayerFiles::Kind::Bios);
			if (wanted.message.empty())
				files.bios = named.bios;
		}
		wanted.bios = files.bios.empty() && !Settings::HasBios();

		if (!named.disc.empty())
		{
			const std::string refusal = WhyRefused(named.disc, PlayerFiles::Kind::Disc);
			if (refusal.empty())
				files.disc = named.disc;
			else
				wanted.message = refusal;
		}
		else if (const std::string kept = Settings::Disc(); FileSystem::FileExists(kept.c_str()))
		{
			files.disc = kept;
		}
		else if (!kept.empty())
		{
			wanted.message = fmt::format("The game disc is no longer at {}.", kept);
		}
		wanted.disc = files.disc.empty();

		if (wanted.disc || wanted.bios)
		{
			if (wanted.message.empty())
				wanted.message = wanted.disc && wanted.bios ? Welcome : wanted.disc ? "Choose your copy of the game disc, or drop it here." :
				                                                                      "Choose a PS2 BIOS, or drop it here.";
			const SetupScreen::Outcome outcome = SetupScreen::Ask(application, wanted, &files);
			if (outcome == SetupScreen::Outcome::Dismissed)
				return Ready{};
			if (outcome != SetupScreen::Outcome::Chosen)
				return std::nullopt;
		}

		if (!files.bios.empty() && !Settings::KeepBios(files.bios))
			return std::nullopt;
		Settings::KeepDisc(files.disc);
		return Ready{.disc = files.disc};
	}
} // namespace AVPE::FirstRun
