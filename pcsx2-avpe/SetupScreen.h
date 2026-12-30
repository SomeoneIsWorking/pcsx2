// The window that asks a player for the game's disc.
#pragma once

#include "pcsx2-avpe/Opening.h"
#include "pcsx2/AVPE/DiscRefusal.h"

#include <QtCore/QSize>

#include <memory>
#include <string>

class QApplication;

namespace AVPE
{
	class ControlChannel;
}

namespace AVPE::SetupScreen
{
	enum class Outcome
	{
		Chosen,
		Dismissed,
		// Nothing can be shown here; the log says why.
		Unavailable,
	};

	struct Answer
	{
		Outcome outcome = Outcome::Unavailable;
		std::string disc;
		Opening opening;
	};

	// Its pictures, beside whatever else the start does. Either of those below waits for them.
	void DrawAhead();
	// Before the game's own window opens. The refusal says why the last disc was not taken, if there was one.
	// Commands reach it through `control`, where there is one.
	Answer Ask(QApplication& application, const DiscRefusal& refusal, ControlChannel* control);
	// What it shows last, "Starting the game", for a disc that nobody had to choose. `size` is in pixels, `scale` the desktop's.
	std::shared_ptr<const StartScene::Picture> Starting(const std::string& disc, QSize size, float scale);
} // namespace AVPE::SetupScreen
