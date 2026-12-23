// Buying units and upgrades from the PC mission HUD, by the Dropship Uplink's rules. Fork-local.

#include "AVPE/MissionHudShop.h"

#include <algorithm>
#include <array>
#include <utility>

namespace AVPE
{
	namespace
	{
		constexpr std::array<std::pair<u32, u32>, 10> Classes{{
			{MissionHudModel::NameCrc("GMarineInfantry"), Symbol::__vt__15GMarineInfantry},
			{MissionHudModel::NameCrc("GMarineCommTech"), Symbol::__vt__15GMarineCommTech},
			{MissionHudModel::NameCrc("GMarineMedic"), Symbol::__vt__12GMarineMedic},
			{MissionHudModel::NameCrc("GSynthetic"), Symbol::__vt__10GSynthetic},
			{MissionHudModel::NameCrc("GMarinePyro"), Symbol::__vt__11GMarinePyro},
			{MissionHudModel::NameCrc("GMarineSmartGunner"), Symbol::__vt__18GMarineSmartGunner},
			{MissionHudModel::NameCrc("GMarineSniper"), Symbol::__vt__13GMarineSniper},
			{MissionHudModel::NameCrc("GMarineSadarTrooper"), Symbol::__vt__19GMarineSadarTrooper},
			{MissionHudModel::NameCrc("GExoSuit"), Symbol::__vt__8GExoSuit},
			{MissionHudModel::NameCrc("GSentryGun"), Symbol::__vt__10GSentryGun},
		}};
	} // namespace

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
			const auto offer = std::ranges::find(model.offers, item.name, &MissionHudOffer::name);
			item.upgradable = offer != model.offers.end() && offer->upgradable;
		}
	}

	bool MissionHudShop::Offered(const MissionHudModel& model)
	{
		return model.base != 0 && !model.offers.empty();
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
				return "The dropship is full.";
			case Refusal::Underway:
				return "A dropship is on its way.";
			case Refusal::Empty:
				return "Choose units first.";
			case Refusal::NoBase:
				return "No Comm Tech is left to call it.";
		}
		return "";
	}

	u32 MissionHudShop::ClassVtable(const u32 name)
	{
		const auto known = std::ranges::find(Classes, name, &std::pair<u32, u32>::first);
		return known == Classes.end() ? 0 : known->second;
	}
} // namespace AVPE
