// Buying units and upgrades from the PC mission HUD, by the Dropship Uplink's rules. Fork-local.

#pragma once

#include "AVPE/MissionHudModel.h"
#include "AVPE/MissionHudGoods.h"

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
			MissionHudGood good;
			u32 cost = 0;
			u32 supply = 0;
			u32 upgrade_cost = 0;
			bool upgradable = false;
			// The order is given; the guest's own mark follows a frame later.
			bool upgraded = false;

			// The model of the unit as it would be sent now.
			u32 Model() const { return upgraded && good.upgrade_model != 0 ? good.upgrade_model : good.model; }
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
			// Of an upgrade: the mission doesn't allow it, or the player has it.
			Locked,
			Done,
		};

		bool open = false;
		// Aliens grow their units themselves; GOrderingMenu ignores its order buttons for them.
		bool upgrades_only = false;
		std::vector<Item> items;
		// Indices into items, in the order chosen.
		std::vector<u32> chosen;

		// Whether this item is a unit to order, and not only an upgrade.
		bool Orders(u32 item) const { return !upgrades_only && items[item].good.IsUnit(); }
		u32 Cost() const;
		u32 Supply() const;
		Refusal CanChoose(const MissionHudModel& model, u32 item) const;
		Refusal CanUpgrade(const MissionHudModel& model, u32 item) const;
		Refusal CanSend(const MissionHudModel& model) const;
		static bool IsEnabled(const MissionHudModel& model, u32 id);
		// Takes over what the guest changed since.
		void Follow(const MissionHudModel& model);

		// Whether there is somebody to order with.
		static bool Offered(const MissionHudModel& model);
		static const char* Explain(Refusal refusal);
	};
} // namespace AVPE
