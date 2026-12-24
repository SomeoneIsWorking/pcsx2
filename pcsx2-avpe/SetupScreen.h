// The window that asks a player for the game's disc and the console's BIOS.
#pragma once

#include <string>

class QApplication;

namespace AVPE::SetupScreen
{
	// Empty for a file the player has not brought yet.
	struct Files
	{
		std::string disc;
		std::string bios;
	};

	struct Wanted
	{
		bool disc = true;
		bool bios = true;
		// What the player reads under the title.
		std::string message;
	};

	enum class Outcome
	{
		Chosen,
		Dismissed,
		// Nothing can be shown here; the log says why.
		Unavailable,
	};

	// Before the game's own window opens.
	Outcome Ask(QApplication& application, const Wanted& wanted, Files* files);
} // namespace AVPE::SetupScreen
