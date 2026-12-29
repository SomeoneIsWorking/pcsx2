// The window that asks a player for the game's disc.
#pragma once

#include "pcsx2/AVPE/DiscRefusal.h"

#include <string>

class QApplication;

namespace AVPE::SetupScreen
{
	enum class Outcome
	{
		Chosen,
		Dismissed,
		// Nothing can be shown here; the log says why.
		Unavailable,
	};

	// Before the game's own window opens. The refusal says why the last disc was not taken, if there was one.
	Outcome Ask(QApplication& application, const DiscRefusal& refusal, std::string* disc);
} // namespace AVPE::SetupScreen
