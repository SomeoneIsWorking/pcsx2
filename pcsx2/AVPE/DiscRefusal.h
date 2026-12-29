// Why a file is not started as the game's disc. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <string>

namespace AVPE
{
	struct DiscRefusal
	{
		enum class Kind : u8
		{
			// Not the disc, or changed.
			Wrong,
			// The disc, but the copy broke off.
			NotWhole,
			// The one of the last time, no longer where it was.
			Gone,
			// Taken for the disc, but the game did not come up from it.
			NotStarted,
		};

		// In words for the player; empty where nothing is refused.
		std::string reason;
		Kind kind = Kind::Wrong;

		explicit operator bool() const { return !reason.empty(); }
	};
} // namespace AVPE
