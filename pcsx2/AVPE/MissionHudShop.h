// Buying units and upgrades from the PC mission HUD, by the Dropship Uplink's rules. Fork-local.

#pragma once

#include "AVPE/MissionHudModel.h"
#include "AVPE/MissionHudTexts.h"

#include <vector>

namespace AVPE
{
	// What the player has put together while the bar shows the units on offer.
	struct MissionHudShop
	{
		// GOrderingIconDisplay's places for ordinary units.
		static inline constexpr u32 MostUnits = 6;

		struct Item
		{
			// Of the unit's class name.
			u32 name = 0;
			u32 cost = 0;
			u32 supply = 0;
			u32 upgrade_cost = 0;
			bool upgradable = false;
			// The order is given; the guest's own mark follows a frame later.
			bool upgraded = false;
			// The game's own words; empty when it has none.
			MissionHudText text;

			bool OffersUpgrade() const { return upgradable && !upgraded; }
		};

		enum class Refusal : u8
		{
			None,
			Credits,
			Supply,
			Full,
			Underway,
			Empty,
			NoBase,
		};

		bool open = false;
		std::vector<Item> items;
		// Indices into items, in the order chosen.
		std::vector<u32> chosen;

		u32 Cost() const;
		u32 Supply() const;
		Refusal CanChoose(const MissionHudModel& model, u32 item) const;
		Refusal CanUpgrade(const MissionHudModel& model, u32 item) const;
		Refusal CanSend(const MissionHudModel& model) const;
		// Takes over what the guest changed since.
		void Follow(const MissionHudModel& model);

		// Whether there is anything to order and somebody to call the dropship.
		static bool Offered(const MissionHudModel& model);
		static const char* Explain(Refusal refusal);
		// The class's vtable, by the CRC of its name; 0 for an unknown one.
		static u32 ClassVtable(u32 name);
	};
} // namespace AVPE
