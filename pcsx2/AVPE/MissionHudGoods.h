// What the guest's ordering menu sells, in its own words. Fork-local.

#pragma once

#include "AVPE/NativeInputCallbacks.h"

#include <string>
#include <vector>

namespace AVPE
{
	struct MissionHudGood
	{
		// The CRC of the unit's class name, or of a vision mode's.
		u32 id = 0;
		// Empty when only the upgrade is sold: a vision mode.
		std::string name;
		std::string description;
		std::string upgrade_name;
		std::string upgrade_description;
		// The menu's own price for the upgrade; 0 leaves it to the class.
		u32 upgrade_cost = 0;
		// CRendStaticSkeletons, for its picture before and after the upgrade.
		u32 model = 0;
		u32 upgrade_model = 0;

		bool IsUnit() const { return !name.empty(); }
	};

	namespace MissionHudGoods
	{
		// CEmbeddedFillData: an object that is still to be made. Class, then its fields' data.
		inline constexpr u32 ClassOffset = 0x04;
		inline constexpr u32 DataOffset = 0x0C;
		// GUnit's CEmbeddedFillData of the menu shown while it is selected.
		inline constexpr u32 UnitMenuOffset = 0x288;

		// The buttons of the ordering menu this unit opens, in the menu's order.
		std::vector<MissionHudGood> Read(const NativeInputCallbacks::Access& read, u32 unit);
	} // namespace MissionHudGoods
} // namespace AVPE
