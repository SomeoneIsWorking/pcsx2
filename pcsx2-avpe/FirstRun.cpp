// What the player still has to bring before the game can start.
#include "pcsx2-avpe/FirstRun.h"

#include "pcsx2-avpe/Settings.h"
#include "pcsx2-avpe/SetupScreen.h"

#include "pcsx2/AVPE/DiscToStart.h"
#include "pcsx2/AVPE/GameDisc.h"

#include "common/FileSystem.h"
#include "common/Timer.h"

#include <lucent/log.h>

namespace AVPE::FirstRun
{
	static std::string WhyNotTheDisc(const std::string& disc)
	{
		const Common::Timer timer;
		std::string refusal = GameDisc::WhyNotTheDisc(disc);
		lucent::info("avpe-setup", "looked at {} for {:.0f} ms: {}", disc, timer.GetTimeMilliseconds(), refusal.empty() ? "the game" : refusal);
		return refusal;
	}

	std::optional<Ready> Prepare(QApplication& application, const std::string& named)
	{
		const DiscToStart found = DiscToStart::Find(
			named, Settings::Disc(), [](const std::string& disc) { return FileSystem::FileExists(disc.c_str()); }, &WhyNotTheDisc);
		if (found.disc.empty())
			return Ask(application, found.refusal);
		Settings::KeepDisc(found.disc);
		return Ready{.disc = found.disc};
	}

	std::optional<Ready> Ask(QApplication& application, const std::string& refusal)
	{
		std::string disc;
		const SetupScreen::Outcome outcome = SetupScreen::Ask(application, refusal, &disc);
		if (outcome == SetupScreen::Outcome::Dismissed)
			return Ready{};
		if (outcome != SetupScreen::Outcome::Chosen)
			return std::nullopt;
		Settings::KeepDisc(disc);
		return Ready{.disc = disc};
	}
} // namespace AVPE::FirstRun
