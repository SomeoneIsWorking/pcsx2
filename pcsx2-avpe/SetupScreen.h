// The window that asks a player for the game's disc.
#pragma once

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

	// Before the game's own window opens. The refusal says why the last disc was not taken; empty where there was none.
	Outcome Ask(QApplication& application, const std::string& refusal, std::string* disc);
} // namespace AVPE::SetupScreen
