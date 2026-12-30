// What the player still has to bring before the game can start.
#pragma once

#include "pcsx2-avpe/Opening.h"
#include "pcsx2/AVPE/DiscRefusal.h"

#include <optional>
#include <string>

class QApplication;

namespace AVPE
{
	class ControlChannel;
}

namespace AVPE::FirstRun
{
	struct Ready
	{
		// Empty when the player closed the window.
		std::string disc;
		Opening opening;
	};

	// The disc named, or else the one of the last time, where it is still the game's; else the one the player chooses in a window,
	// which also says what was wrong. Nothing when that window fails. Commands reach that window through `control`, where there is one.
	std::optional<Ready> Prepare(QApplication& application, const std::string& named, ControlChannel* control);
	// Asks in that window, which says why the last one was refused, if it was.
	std::optional<Ready> Ask(QApplication& application, const DiscRefusal& refusal, ControlChannel* control);
} // namespace AVPE::FirstRun
