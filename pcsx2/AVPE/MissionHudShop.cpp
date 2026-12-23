// Buying units and upgrades from the PC mission HUD, by the Dropship Uplink's rules. Fork-local.

#include "AVPE/MissionHudShop.h"

#include <algorithm>

namespace AVPE
{
	u32 MissionHudShop::Cost() const
	{
		u32 cost = 0;
		for (const u32 item : chosen)
			cost += items[item].cost;
		return cost;
	}

	u32 MissionHudShop::Supply() const
	{
		u32 supply = 0;
		for (const u32 item : chosen)
			supply += items[item].supply;
		return supply;
	}

	MissionHudShop::Refusal MissionHudShop::CanChoose(const MissionHudModel& model, const u32 item) const
	{
		if (!Orders(item))
			return items[item].upgraded ? Refusal::Done : Refusal::Locked;
		if (chosen.size() >= MostUnits)
			return Refusal::Full;
		if (static_cast<float>(Cost() + items[item].cost) > model.credits)
			return Refusal::Credits;
		if (model.unit_count + model.supply_underway + Supply() + items[item].supply > model.unit_cap)
			return Refusal::Supply;
		return Refusal::None;
	}

	MissionHudShop::Refusal MissionHudShop::CanUpgrade(const MissionHudModel& model, const u32 item) const
	{
		return static_cast<float>(Cost() + items[item].upgrade_cost) > model.credits ? Refusal::Credits : Refusal::None;
	}

	MissionHudShop::Refusal MissionHudShop::CanSend(const MissionHudModel& model) const
	{
		if (model.base == 0)
			return Refusal::NoBase;
		if (model.dropship_underway)
			return Refusal::Underway;
		if (chosen.empty())
			return Refusal::Empty;
		if (static_cast<float>(Cost()) > model.credits)
			return Refusal::Credits;
		if (model.unit_count + model.supply_underway + Supply() > model.unit_cap)
			return Refusal::Supply;
		return Refusal::None;
	}

	void MissionHudShop::Follow(const MissionHudModel& model)
	{
		for (Item& item : items)
		{
			const auto tech = std::ranges::find(model.techs, item.good.id, &MissionHudTech::id);
			item.upgradable = tech != model.techs.end() && tech->upgradable;
			item.upgraded |= tech != model.techs.end() && tech->upgraded;
		}
	}

	bool MissionHudShop::IsEnabled(const MissionHudModel& model, const u32 id)
	{
		// As GxTechTree::IsEnabled: what the tree does not know is always sold.
		const auto tech = std::ranges::find(model.techs, id, &MissionHudTech::id);
		return tech == model.techs.end() || tech->enabled;
	}

	bool MissionHudShop::Offered(const MissionHudModel& model)
	{
		return model.base != 0;
	}

	const char* MissionHudShop::Explain(const Refusal refusal)
	{
		switch (refusal)
		{
			case Refusal::None:
				return "";
			case Refusal::Credits:
				return "Not enough credits.";
			case Refusal::Supply:
				return "No room for more units.";
			case Refusal::Full:
				return "Six is the most at a time.";
			case Refusal::Underway:
				return "Reinforcements are on their way.";
			case Refusal::Empty:
				return "Choose units first.";
			case Refusal::NoBase:
				return "Nobody is left to call them.";
			case Refusal::Locked:
				return "It can't be upgraded in this mission.";
			case Refusal::Done:
				return "Upgraded.";
		}
		return "";
	}
} // namespace AVPE
