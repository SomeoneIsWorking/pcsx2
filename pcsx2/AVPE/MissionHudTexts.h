// The Dropship Uplink's own names and descriptions of units and upgrades. Fork-local.

#pragma once

#include "AVPE/NativeInputCallbacks.h"

#include <map>
#include <string>

namespace AVPE
{
	struct MissionHudText
	{
		std::string name;
		std::string description;
		std::string upgrade_name;
		std::string upgrade_description;
	};

	namespace MissionHudTexts
	{
		// CEmbeddedFillData: an object that is still to be made. Class, then its fields' data.
		inline constexpr u32 ClassOffset = 0x04;
		inline constexpr u32 DataOffset = 0x0C;
		// GUnit's CEmbeddedFillData of the menu shown while it is selected.
		inline constexpr u32 UnitMenuOffset = 0x288;

		// By the CRC of the unit's class name, from the menu this unit opens.
		std::map<u32, MissionHudText> Read(const NativeInputCallbacks::Access& read, u32 unit);
	} // namespace MissionHudTexts
} // namespace AVPE
