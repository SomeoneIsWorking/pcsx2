// What the player still has to bring before the game can start.
#include "pcsx2-avpe/FirstRun.h"

#include "pcsx2-avpe/Settings.h"
#include "pcsx2-avpe/SetupScreen.h"

#include "pcsx2/AVPE/DiscToStart.h"
#include "pcsx2/AVPE/GameDisc.h"

#include "common/FileSystem.h"
#include "common/Path.h"
#include "common/Timer.h"

#include <lucent/log.h>

#include <utility>

namespace AVPE::FirstRun
{
	static DiscRefusal WhyNotTheDisc(const std::string& disc)
	{
		const Common::Timer timer;
		DiscRefusal refusal = GameDisc::WhyNotTheDisc(disc);
		// Not where it lies: the log goes along with a player's report.
		lucent::info("avpe-setup", "looked at {} for {:.0f} ms: {}", Path::GetFileName(disc), timer.GetTimeMilliseconds(), refusal ? refusal.reason : "the game");
		return refusal;
	}

	std::optional<Ready> Prepare(QApplication& application, const std::string& named, ControlChannel* const control)
	{
		const DiscToStart found = DiscToStart::Find(
			named, Settings::Disc(), [](const std::string& disc) { return FileSystem::FileExists(disc.c_str()); }, &WhyNotTheDisc);
		if (found.disc.empty())
			return Ask(application, found.refusal, control);
		Settings::KeepDisc(found.disc);
		return Ready{.disc = found.disc};
	}

	std::optional<Ready> Ask(QApplication& application, const DiscRefusal& refusal, ControlChannel* const control)
	{
		SetupScreen::Answer answer = SetupScreen::Ask(application, refusal, control);
		if (answer.outcome == SetupScreen::Outcome::Dismissed)
			return Ready{};
		if (answer.outcome != SetupScreen::Outcome::Chosen)
			return std::nullopt;
		Settings::KeepDisc(answer.disc);
		return Ready{.disc = std::move(answer.disc), .opening = std::move(answer.opening)};
	}
} // namespace AVPE::FirstRun
