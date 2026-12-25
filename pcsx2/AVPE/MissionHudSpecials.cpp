// The orders only some units have, as the PC mission HUD names and prices them. Fork-local.

#include "AVPE/MissionHudSpecials.h"

#include "AVPE/GuestSymbols.h"
#include "AVPE/MissionHudModel.h"

#include <algorithm>
#include <array>
#include <unordered_map>

namespace AVPE::MissionHudSpecials
{
	namespace
	{
		using NativeInputCallbacks::Access;

		constexpr u32 Name(const char* const name) { return MissionHudModel::NameCrc(name); }

		struct Orders
		{
			u32 item;
			HudSpecialInfo plain;
			HudSpecialInfo shifted;
		};

		constexpr HudSpecialInfo Heal{"Heal", "Treat the wounds."};
		constexpr HudSpecialInfo Frenzy{"Frenzy", "Fire everything at once."};
		constexpr HudSpecialInfo Hatch{"Hatch", "Let the facehugger out."};
		constexpr HudSpecialInfo BecomeQueen{"Become a Queen", "The hive has none.", Name("GQueen")};
		constexpr u32 Praetorian = Name("AlienPraetorian_SpecialButton");
		constexpr u32 Queen = Name("AlienQueen_SpecialButton");
		constexpr u32 Egg = Name("AlienEgg_SpecialButton");

		// The items that open the ordering menu have no plain order here: the bar's shop replaces it.
		constexpr std::array<Orders, 18> Table{{
			{Name("MarineCommTech_SpecialButton"), {}, {}},
			{Name("MarineSynthetic_SpecialButton"), {"Drop", "Put down what the unit carries."}, {}},
			{Name("MarineAtmos_SpecialButton"), {"Set Up", "Set the machine up here."}, {}},
			{Name("MarineDemoKit_SpecialButton"), {"Trigger", "Set off the charge."}, {}},
			{Name("MarineLoader_SpecialButton"), {"Drop", "Put down what the loader carries."}, {"Climb Out", "Leave the loader."}},
			{Name("AlienBasic_SpecialButton"), {"Drop", "Put down what the alien carries."}, {}},
			{Name("AlienWorker_SpecialButton"), {"Hive Node", "Build a node that makes the hive larger. Puts down what the drone carries first.", Name("GHiveNode")}, {}},
			{Praetorian, {"Become a Carrier", "It carries and throws facehuggers.", Name("GAlienCarrier")},
				{"Become a Ravager", "The strongest fighter of the hive.", Name("GAlienRavager")}},
			{Queen, {}, {"Egg Sack", "Grow a sack that lays eggs, or leave it to walk.", Name("GEggSack")}},
			{Egg, Hatch, {"Mutate", "Let a Praetorian grow in the egg."}},
			{Name("AlienPraetorianEgg_SpecialButton"), Hatch, {}},
			{Name("AlienCarrier_SpecialButton"), {"Recall Huggers", "Call the facehuggers back."}, {"Throw Huggers", "Let the facehuggers go."}},
			{Name("AlienHiding_SpecialButton"), {"Come Out", "Leave the hiding place."}, {}},
			{Name("PredatorSkullKeeper_SpecialButton"), {}, {}},
			{Name("PredatorSentryGun_SpecialButton"), {"Set Up", "Set the gun up here."}, {}},
			{Name("PredatorBasic_SpecialButton"), {"Cloak", "Turn the cloak on or off."}, Heal},
			{Name("PredatorHydra_SpecialButton"), Frenzy, Heal},
			{Name("PredatorEnder_SpecialButton"), Frenzy, Heal},
		}};

		constexpr HudSpecialInfo Other{"Special", "The unit's own order."};

		u32 FindClass(const Access& read, const u32 name)
		{
			// Class entries are the program's own data, so they stay where they are.
			static std::unordered_map<u32, u32> s_entries;
			if (const auto known = s_entries.find(name); known != s_entries.end())
				return known->second;
			u32 database = 0;
			u32 entries = 0;
			if (!read.word(Symbol::ClassTypeDatabase__14ClassTypeEntry, &database) || !read.word(database, &entries))
				return 0;
			for (u32 index = 0; index < MaxClasses; index++)
			{
				u32 entry = 0;
				u32 id = 0;
				if (!read.word(entries + index * sizeof(u32), &entry) || entry == 0 || !read.word(entry, &id))
					return 0;
				if (id == name)
					return s_entries.emplace(name, entry).first->second;
			}
			return 0;
		}

		u32 ReadClassCost(const Access& read, const u32 name)
		{
			constexpr u32 MaxFields = 256;
			const u32 entry = name == 0 ? 0 : FindClass(read, name);
			u32 field = 0;
			if (entry == 0 || !read.word(entry + EntryDefaultsOffset, &field))
				return 0;
			for (u32 count = 0; count < MaxFields && read.is_address(field); count++)
			{
				u32 id = 0;
				u32 size = 0;
				u32 value = 0;
				if (!read.word(field, &id) || id == 0 || !read.word(field + 4, &size))
					return 0;
				if (id == Name("Cost"))
					return read.word(field + 8, &value) ? value : 0;
				field += 8 + (size & 0xFFFF);
			}
			return 0;
		}
	} // namespace

	const HudSpecialInfo* Find(const MissionHudModel& model, const bool shifted)
	{
		if (model.special_item == 0 || model.units.empty())
			return nullptr;
		// A Praetorian of a hive without a Queen can only become one.
		if (model.special_name == Praetorian && model.base == 0)
			return shifted ? nullptr : &BecomeQueen;
		const auto orders = std::ranges::find(Table, model.special_name, &Orders::item);
		if (orders == Table.end())
			return shifted ? nullptr : &Other;
		const HudSpecialInfo& info = shifted ? orders->shifted : orders->plain;
		return info.title == nullptr ? nullptr : &info;
	}

	bool CanPay(const MissionHudModel& model, const bool shifted)
	{
		if (!shifted)
			return static_cast<float>(model.special_cost) <= model.credits;
		// The price of the eggs is that of all together.
		const size_t payers = model.special_name == Egg ? std::max<size_t>(model.units.size(), 1) : 1;
		return static_cast<float>(model.shifted_special_cost) <= model.credits * static_cast<float>(payers);
	}

	void ReadPrices(const Access& read, MissionHudModel* const model)
	{
		const HudSpecialInfo* const plain = Find(*model, false);
		const HudSpecialInfo* const shifted = Find(*model, true);
		model->special_cost = plain == nullptr ? 0 : ReadClassCost(read, plain->priced_as);
		model->shifted_special_cost = shifted == nullptr ? 0 : ReadClassCost(read, shifted->priced_as);
		if (model->special_name == Queen && !model->units.empty())
		{
			u32 sack = 0;
			if (read.word(model->units.front().object + QueenSackOffset, &sack) && sack != 0)
				model->shifted_special_cost = 0;
		}
		else if (model->special_name == Egg)
		{
			for (const MissionHudUnit& unit : model->units)
			{
				u32 cost = 0;
				if (read.word(unit.object + EggMutationCostOffset, &cost))
					model->shifted_special_cost += cost;
			}
		}
	}
} // namespace AVPE::MissionHudSpecials
