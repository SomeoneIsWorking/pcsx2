// The camera flight that opens a mission. Fork-local.

#pragma once

#include "AVPE/GuestObjects.h"
#include "AVPE/GuestSymbols.h"

#include <functional>

namespace AVPE::MissionIntro
{
	// Set for as long as a GSkipLevelIntro lives. Its button is registered only 1.5 s into the mission.
	inline constexpr u32 RunningAddress = Symbol::bSuspend__9GObjectAI;

	inline bool Runs(const std::function<bool(u32, u32*)>& word = GuestObjects::ReadWord)
	{
		u32 value = 0;
		return word(RunningAddress & ~3u, &value) && ((value >> ((RunningAddress & 3) * 8)) & 0xFF) != 0;
	}
} // namespace AVPE::MissionIntro
