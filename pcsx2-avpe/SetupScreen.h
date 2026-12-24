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

	// Before the game's own window opens. The message stands under the title.
	Outcome Ask(QApplication& application, const std::string& message, std::string* disc);
} // namespace AVPE::SetupScreen
