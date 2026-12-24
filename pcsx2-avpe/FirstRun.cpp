// What the player still has to bring before the game can start.
#include "pcsx2-avpe/FirstRun.h"

#include "pcsx2-avpe/Settings.h"
#include "pcsx2-avpe/SetupScreen.h"

#include "pcsx2/AVPE/GameDisc.h"

#include "common/FileSystem.h"

#include <lucent/log.h>

#include <fmt/format.h>

namespace AVPE::FirstRun
{
	std::optional<Ready> Prepare(QApplication& application, const Named& named)
	{
		if (!named.unjudged_disc.empty())
			return Ready{.disc = named.unjudged_disc};

		std::string message = "Choose your copy of the game disc, or drop it here.";
		std::string disc;
		if (!named.disc.empty())
		{
			const std::string refusal = GameDisc::WhyNotTheDisc(named.disc);
			if (refusal.empty())
				disc = named.disc;
			else
				message = refusal;
		}
		else if (const std::string kept = Settings::Disc(); FileSystem::FileExists(kept.c_str()))
			disc = kept;
		else if (!kept.empty())
			message = fmt::format("The game disc is no longer at {}.", kept);

		if (disc.empty())
		{
			const SetupScreen::Outcome outcome = SetupScreen::Ask(application, message, &disc);
			if (outcome == SetupScreen::Outcome::Dismissed)
				return Ready{};
			if (outcome != SetupScreen::Outcome::Chosen)
				return std::nullopt;
		}
		Settings::KeepDisc(disc);
		return Ready{.disc = disc};
	}
} // namespace AVPE::FirstRun
