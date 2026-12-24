// What the player still has to bring before the game can start.
#pragma once

#include <optional>
#include <string>

class QApplication;

namespace AVPE::FirstRun
{
	struct Named
	{
		// Judged and kept, as if chosen on the setup screen.
		std::string disc;
		std::string bios;
		// For tests: run as it is, and nothing is asked.
		std::string unjudged_disc;
	};

	struct Ready
	{
		std::string disc;
	};

	// Asks in a window for whatever is missing. Nothing when the player closes it or it cannot open.
	std::optional<Ready> Prepare(QApplication& application, const Named& named);
} // namespace AVPE::FirstRun
