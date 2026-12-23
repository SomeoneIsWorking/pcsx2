// The date and time the game puts on saves: the PC's. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"

#include "common/Pcsx2Defs.h"

#include <array>
#include <ctime>

namespace AVPE::NativeClock
{
	// Makes local time of the PS2's clock, by a time zone and summer time set in the PS2's own menu.
	inline constexpr u32 LocalTimePc = Symbol::sceScfGetLocalTimefromRTC;

	// sceCdCLOCK: {status, second, minute, hour, nothing, day, month, year}, two decimal digits in each.
	std::array<u8, 8> ClockOf(const std::tm& time);

	// EE thread.
	void Install();
	void Answer();
} // namespace AVPE::NativeClock
