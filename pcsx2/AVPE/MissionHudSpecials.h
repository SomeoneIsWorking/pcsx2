// The orders only some units have, as the PC mission HUD names and prices them. Fork-local.

#pragma once

#include "AVPE/NativeInputCallbacks.h"

namespace AVPE
{
	struct MissionHudModel;

	struct HudSpecialInfo
	{
		const char* title = nullptr;
		const char* hint = nullptr;
		// The CRC of the class whose price the order takes; 0 when it is free or priced by the unit.
		u32 priced_as = 0;
	};

	// A unit menu's special item gives one order, and another while the controller's L1 is held.
	namespace MissionHudSpecials
	{
		// GObject's class entries: an array of pointers ended by 0; class CRC first.
		inline constexpr u32 EntryDefaultsOffset = 0x18;
		inline constexpr u32 MaxClasses = 4096;
		// GQueen's sack, and what it costs one GEgg to become a Praetorian's.
		inline constexpr u32 QueenSackOffset = 0xD6C;
		inline constexpr u32 EggMutationCostOffset = 0xD44;

		// The selection's order; nullptr when it has none that the bar should give.
		const HudSpecialInfo* Find(const MissionHudModel& model, bool shifted);
		// Whether the money lasts for at least one of the selected units; without it the game ignores the order.
		bool CanPay(const MissionHudModel& model, bool shifted);
		// Fills in the prices of both orders.
		void ReadPrices(const NativeInputCallbacks::Access& read, MissionHudModel* model);
	} // namespace MissionHudSpecials
} // namespace AVPE
