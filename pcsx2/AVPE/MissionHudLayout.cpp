// The orders and the places of everything on the PC mission HUD. Fork-local.

#include "AVPE/MissionHudLayout.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>

namespace AVPE
{
	namespace
	{
		// The left of the grid's rows lies under the left hand, as in a grid-hotkey RTS.
		constexpr std::array<HudCommandInfo, 11> CommandTable{{
			{HudCommand::Move, 'M', 0, 0, true, "Move", "Click a place. A right click does the same."},
			{HudCommand::Attack, 'A', 1, 0, true, "Attack", "Click an enemy, or a place to fight on the way to."},
			{HudCommand::Patrol, 'P', 2, 0, true, "Patrol", "Click a place. The units walk between it and here."},
			{HudCommand::Follow, 'F', 3, 0, true, "Follow", "Click a unit to stay with and guard."},
			{HudCommand::Waypoints, 'W', 4, 0, true, "Waypoints", "Click each place in turn, then right-click to go."},
			{HudCommand::Aggressive, 'Z', 0, 1, false, "Aggressive", "Attack and chase every enemy in sight."},
			{HudCommand::Defensive, 'X', 1, 1, false, "Defensive", "Attack enemies that come near, then return."},
			{HudCommand::StandGround, 'C', 2, 1, false, "Stand Ground", "Attack without leaving this place."},
			{HudCommand::NoAttack, 'V', 3, 1, false, "No Attack", "Hold fire."},
			{HudCommand::Special, 'Q', 0, 2, false, "", ""},
			{HudCommand::Reinforce, 'R', 4, 2, false, "Reinforcements", "Order units and upgrades for credits."},
		}};

		constexpr std::array<HudSpecialInfo, 15> SpecialTable{{
			{MissionHudModel::NameCrc("MarineSynthetic_SpecialButton"), "Drop", "Put down what the unit carries."},
			{MissionHudModel::NameCrc("MarineAtmos_SpecialButton"), "Set Up", "Set the machine up here."},
			{MissionHudModel::NameCrc("MarineDemoKit_SpecialButton"), "Trigger", "Set off the charge."},
			{MissionHudModel::NameCrc("MarineLoader_SpecialButton"), "Drop", "Put down what the loader carries."},
			{MissionHudModel::NameCrc("AlienBasic_SpecialButton"), "Drop", "Put down what the alien carries."},
			{MissionHudModel::NameCrc("AlienWorker_SpecialButton"), "Special", "The drone's own order."},
			{MissionHudModel::NameCrc("AlienPraetorian_SpecialButton"), "Mutate", "Change into a stronger form."},
			{MissionHudModel::NameCrc("AlienQueen_SpecialButton"), "Hive", "Spend the hive's strength."},
			{MissionHudModel::NameCrc("AlienEgg_SpecialButton"), "Hatch", "Let the facehugger out."},
			{MissionHudModel::NameCrc("AlienPraetorianEgg_SpecialButton"), "Hatch", "Let the facehugger out."},
			{MissionHudModel::NameCrc("AlienCarrier_SpecialButton"), "Recall Huggers", "Call the facehuggers back."},
			{MissionHudModel::NameCrc("AlienHiding_SpecialButton"), "Come Out", "Leave the hiding place."},
			{MissionHudModel::NameCrc("PredatorSentryGun_SpecialButton"), "Set Up", "Set the gun up here."},
			{MissionHudModel::NameCrc("PredatorBasic_SpecialButton"), "Cloak", "Turn the cloak on or off."},
			{MissionHudModel::NameCrc("PredatorHydra_SpecialButton"), "Frenzy", "Fire everything at once."},
		}};
		// These open the guest's ordering menu, which the shop replaces.
		constexpr std::array<u32, 2> OrderingOrders{
			MissionHudModel::NameCrc("MarineCommTech_SpecialButton"), MissionHudModel::NameCrc("PredatorSkullKeeper_SpecialButton")};
		constexpr HudSpecialInfo OtherSpecial{0, "Special", "The unit's own order."};

		constexpr std::array<std::pair<u32, const char*>, 66> UnitNames{{
			{Symbol::__vt__15GMarineInfantry, "Infantry"},
			{Symbol::__vt__11GMarinePyro, "Flamethrower"},
			{Symbol::__vt__18GMarineSmartGunner, "Smartgunner"},
			{Symbol::__vt__19GMarineSadarTrooper, "SADAR"},
			{Symbol::__vt__13GMarineSniper, "Sniper"},
			{Symbol::__vt__12GMarineMedic, "Medic"},
			{Symbol::__vt__15GMarineCommTech, "Comm Tech"},
			{Symbol::__vt__7GMarine, "Marine"},
			{Symbol::__vt__8GExoSuit, "Exosuit"},
			{Symbol::__vt__10GSynthetic, "Synthetic"},
			{Symbol::__vt__18GEnhancedSynthetic, "Synthetic"},
			{Symbol::__vt__17GSyntheticArmless, "Synthetic"},
			{Symbol::__vt__10GSentryGun, "Sentry Gun"},
			{Symbol::__vt__15GAtmosProcessor, "Processor"},
			{Symbol::__vt__9GCommLink, "Comm Link"},
			{Symbol::__vt__12GNPCKadensky, "Kadinsky"},
			{Symbol::__vt__10GScientist, "Scientist"},
			{Symbol::__vt__9GExplorer, "Explorer"},
			{Symbol::__vt__8GCultist, "Cultist"},
			{Symbol::__vt__8GRancher, "Rancher"},
			{Symbol::__vt__7GWorker, "Worker"},
			{Symbol::__vt__6GMiner, "Miner"},
			{Symbol::__vt__9GCivilian, "Civilian"},
			{Symbol::__vt__7GHugger, "Facehugger"},
			{Symbol::__vt__17GPraetorianHugger, "Facehugger"},
			{Symbol::__vt__13GChestBurster, "Burster"},
			{Symbol::__vt__11GAlienDrone, "Drone"},
			{Symbol::__vt__12GAlienRunner, "Runner"},
			{Symbol::__vt__13GAlienWarrior, "Warrior"},
			{Symbol::__vt__10GPredAlien, "Predalien"},
			{Symbol::__vt__16GAlienPraetorian, "Praetorian"},
			{Symbol::__vt__13GAlienCarrier, "Carrier"},
			{Symbol::__vt__13GAlienRavager, "Ravager"},
			{Symbol::__vt__6GQueen, "Queen"},
			{Symbol::__vt__14GTutorialQueen, "Queen"},
			{Symbol::__vt__10GPredQueen, "Queen"},
			{Symbol::__vt__8GEggSack, "Egg Sac"},
			{Symbol::__vt__4GEgg, "Egg"},
			{Symbol::__vt__12GTutorialEgg, "Egg"},
			{Symbol::__vt__11GEggFertile, "Egg"},
			{Symbol::__vt__16GEggFertileSmall, "Egg"},
			{Symbol::__vt__17GEggFertileMedium, "Egg"},
			{Symbol::__vt__16GEggFertileLarge, "Egg"},
			{Symbol::__vt__14GPraetorianEgg, "Egg"},
			{Symbol::__vt__21GPraetorianEggFertile, "Egg"},
			{Symbol::__vt__26GPraetorianEggFertileSmall, "Egg"},
			{Symbol::__vt__27GPraetorianEggFertileMedium, "Egg"},
			{Symbol::__vt__26GPraetorianEggFertileLarge, "Egg"},
			{Symbol::__vt__9GHiveNode, "Hive Node"},
			{Symbol::__vt__7GCocoon, "Cocoon"},
			{Symbol::__vt__18GPredatorUnBlooded, "Brawler"},
			{Symbol::__vt__16GPredatorBlooded, "Spear Master"},
			{Symbol::__vt__16GPredatorWarrior, "Hunter"},
			{Symbol::__vt__21GPredatorSilentHunter, "Stalker"},
			{Symbol::__vt__21GPredatorMasterHunter, "Disc Master"},
			{Symbol::__vt__17GPredatorVanguard, "Vanguard"},
			{Symbol::__vt__14GPredatorHydra, "Hydra"},
			{Symbol::__vt__15GPredatorBlazer, "Blazer"},
			{Symbol::__vt__16GPredatorAncient, "Ancient"},
			{Symbol::__vt__14GPredatorEnder, "Elder"},
			{Symbol::__vt__16GPredatorInjured, "Predator"},
			{Symbol::__vt__9GPredator, "Predator"},
			{Symbol::__vt__12GSkullKeeper, "Shrine"},
			{Symbol::__vt__14GPredSentryGun, "PredGun"},
			{Symbol::__vt__12GPredCloaker, "Cloaker"},
			{Symbol::__vt__10GStructure, "Structure"},
		}};

		constexpr std::string_view CellKeys = "QWERTASDFGZXCVB";
		static_assert(CellKeys.size() == MissionHudLayout::Columns * MissionHudLayout::Rows);

		bool Contains(const DisplayRect& rect, const float x, const float y)
		{
			return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
		}
	} // namespace

	MissionHudLayout MissionHudLayout::Make(const DisplayRect& display, const MissionHudModel& model, const MissionHudShop& shop)
	{
		constexpr float BarHeight = 172.0f;
		constexpr float Margin = 10.0f;
		constexpr float MapSize = 152.0f;
		constexpr float CellGap = 4.0f;
		// Three rows, or two of larger ones when the shop's items leave the room.
		const bool large = shop.open && shop.items.size() <= Columns * LargeRows;
		const u32 rows = large ? LargeRows : Rows;
		const float cell_size = (MapSize - static_cast<float>(rows - 1) * CellGap) / static_cast<float>(rows);
		constexpr float ResourcesWidth = 92.0f;
		constexpr float TabWidth = 74.0f;
		constexpr float TabHeight = 24.0f;
		constexpr float HeaderHeight = 28.0f;
		constexpr float TileAspect = 1.12f;
		constexpr float TileGap = 5.0f;
		constexpr float LargestTile = 84.0f;

		MissionHudLayout layout;
		const float s = layout.scale = (display.bottom - display.top) / DesignHeight;
		layout.bar = {display.left, display.bottom - BarHeight * s, display.right, display.bottom};
		const float top = layout.bar.top + Margin * s;
		layout.map_room = {display.left + Margin * s, top, display.left + (Margin + MapSize) * s, top + MapSize * s};
		const float picture_width = display.right - display.left;
		const float picture_height = display.bottom - display.top;
		layout.minimap = model.map.right <= model.map.left ? layout.map_room : DisplayRect{display.left + model.map.left * picture_width, display.top + model.map.top * picture_height, display.left + model.map.right * picture_width, display.top + model.map.bottom * picture_height};
		layout.resources = {display.right - (Margin + ResourcesWidth) * s, top, display.right - Margin * s, top + MapSize * s};

		const float grid_width = Columns * cell_size + (Columns - 1) * CellGap;
		const float grid_left = layout.resources.left - (Margin + grid_width) * s;
		for (u32 cell = 0; cell < Columns * rows; cell++)
		{
			const float left = grid_left + static_cast<float>(cell % Columns) * (cell_size + CellGap) * s;
			const float cell_top = top + static_cast<float>(cell / Columns) * (cell_size + CellGap) * s;
			layout.cells[cell] = {left, cell_top, left + cell_size * s, cell_top + cell_size * s};
		}
		layout.selection = {layout.map_room.right + Margin * s, top, grid_left - Margin * s, top + MapSize * s};

		const float width = layout.selection.right - layout.selection.left;
		const float height = layout.selection.bottom - layout.selection.top - HeaderHeight * s;
		const u32 count = shop.open ? 0 : static_cast<u32>(model.units.size());
		if (count > 1 && width > 0.0f)
		{
			// The fewest rows whose tiles all fit.
			for (u32 rows = 1; rows <= count; rows++)
			{
				const u32 columns = (count + rows - 1) / rows;
				const float tile_width = std::min({LargestTile * s,
					(width - static_cast<float>(columns - 1) * TileGap * s) / static_cast<float>(columns),
					(height - static_cast<float>(rows - 1) * TileGap * s) / static_cast<float>(rows) / TileAspect});
				const float next_columns = static_cast<float>((count + rows) / (rows + 1));
				const float next = std::min({LargestTile * s, (width - (next_columns - 1.0f) * TileGap * s) / next_columns,
					(height - static_cast<float>(rows) * TileGap * s) / static_cast<float>(rows + 1) / TileAspect});
				if (next > tile_width)
					continue;
				for (u32 unit = 0; unit < count; unit++)
				{
					const float left = layout.selection.left + static_cast<float>(unit % columns) * (tile_width + TileGap * s);
					const float tile_top = layout.selection.top + HeaderHeight * s +
					                       static_cast<float>(unit / columns) * (tile_width * TileAspect + TileGap * s);
					layout.units.push_back({left, tile_top, left + tile_width, tile_top + tile_width * TileAspect});
				}
				break;
			}
		}

		if (shop.open)
			layout.PlaceShop(shop);

		float tab = layout.selection.left;
		for (size_t group = 0; group < model.groups.size(); group++)
		{
			if (model.groups[group] == 0)
				continue;
			layout.groups[group] = {tab, layout.bar.top - TabHeight * s, tab + TabWidth * s, layout.bar.top};
			tab += (TabWidth + CellGap) * s;
		}
		return layout;
	}

	void MissionHudLayout::PlaceShop(const MissionHudShop& shop)
	{
		constexpr float HeaderHeight = 26.0f;
		constexpr float ButtonHeight = 36.0f;
		constexpr float SendWidth = 130.0f;
		constexpr float CloseWidth = 96.0f;
		constexpr float LargestSlot = 74.0f;
		constexpr float Gap = 6.0f;
		// Of a tile, in its lower right corner.
		constexpr float UpgradeShare = 0.46f;

		offers.assign(shop.items.size(), {});
		upgrades.assign(shop.items.size(), {});
		for (u32 item = 0; item < shop.items.size() && item < cells.size(); item++)
		{
			const DisplayRect& cell = cells[item];
			if (shop.items[item].good.IsUnit())
				offers[item] = cell;
			if (!shop.items[item].OffersUpgrade())
				continue;
			upgrades[item] = cell;
			if (shop.items[item].good.IsUnit())
			{
				upgrades[item].left = std::lerp(cell.right, cell.left, UpgradeShare);
				upgrades[item].top = std::lerp(cell.bottom, cell.top, UpgradeShare);
			}
		}

		const float s = scale;
		const float slot = std::min({LargestSlot * s,
			(selection.right - selection.left - static_cast<float>(chosen.size() - 1) * Gap * s) / static_cast<float>(chosen.size()),
			selection.bottom - selection.top - (HeaderHeight + ButtonHeight + 2.0f * Gap) * s});
		for (u32 index = 0; index < chosen.size(); index++)
		{
			const float left = selection.left + static_cast<float>(index) * (slot + Gap * s);
			chosen[index] = {left, selection.top + HeaderHeight * s, left + slot, selection.top + HeaderHeight * s + slot};
		}
		send = {selection.left, selection.bottom - ButtonHeight * s, selection.left + SendWidth * s, selection.bottom};
		close = {send.right + Gap * s, send.top, send.right + (Gap + CloseWidth) * s, send.bottom};
	}

	HudTarget MissionHudLayout::At(const float x, const float y, const MissionHudModel& model) const
	{
		for (u32 group = 0; group < groups.size(); group++)
		{
			if (Contains(groups[group], x, y))
				return {HudTarget::Kind::Group, group};
		}
		if (!Contains(bar, x, y))
			return {};
		if (Contains(minimap, x, y))
			return {HudTarget::Kind::Minimap, 0};
		if (!offers.empty())
		{
			for (u32 item = 0; item < offers.size(); item++)
			{
				if (Contains(upgrades[item], x, y))
					return {HudTarget::Kind::Upgrade, item};
				if (Contains(offers[item], x, y))
					return {HudTarget::Kind::Offer, item};
			}
			for (u32 place = 0; place < chosen.size(); place++)
			{
				if (Contains(chosen[place], x, y))
					return {HudTarget::Kind::Chosen, place};
			}
			return {Contains(send, x, y) ? HudTarget::Kind::Send : Contains(close, x, y) ? HudTarget::Kind::Close :
																							HudTarget::Kind::Bar,
				0};
		}
		for (u32 unit = 0; unit < units.size(); unit++)
		{
			if (Contains(units[unit], x, y))
				return {HudTarget::Kind::Unit, unit};
		}
		for (u32 command = 0; command < CommandTable.size(); command++)
		{
			if (Offers(model, CommandTable[command].command) && Contains(Cell(CommandTable[command]), x, y))
				return {HudTarget::Kind::Order, command};
		}
		return {HudTarget::Kind::Bar, 0};
	}

	std::span<const HudCommandInfo> MissionHudLayout::Commands()
	{
		return CommandTable;
	}

	const HudCommandInfo& MissionHudLayout::Info(const HudCommand command)
	{
		return *std::ranges::find(CommandTable, command, &HudCommandInfo::command);
	}

	const HudCommandInfo* MissionHudLayout::ForKey(const char key)
	{
		const auto info = std::ranges::find(CommandTable, key, &HudCommandInfo::key);
		return info == CommandTable.end() ? nullptr : &*info;
	}

	char MissionHudLayout::CellKey(const u32 cell)
	{
		return CellKeys[cell];
	}

	HudTarget MissionHudLayout::ForShopKey(const char key, const bool shift) const
	{
		const size_t cell = CellKeys.find(key);
		if (cell >= offers.size())
			return {};
		const DisplayRect none;
		const u32 item = static_cast<u32>(cell);
		if (shift || offers[item] == none)
			return upgrades[item] == none ? HudTarget{} : HudTarget{HudTarget::Kind::Upgrade, item};
		return {HudTarget::Kind::Offer, item};
	}

	bool MissionHudLayout::Offers(const MissionHudModel& model, const HudCommand command)
	{
		if (command == HudCommand::Reinforce)
			return MissionHudShop::Offered(model);
		if (command == HudCommand::Special)
			return model.special_item != 0 && !model.units.empty() && std::ranges::find(OrderingOrders, model.special_name) == OrderingOrders.end();
		return !model.units.empty();
	}

	const HudSpecialInfo& MissionHudLayout::Special(const u32 name)
	{
		const auto info = std::ranges::find(SpecialTable, name, &HudSpecialInfo::name);
		return info == SpecialTable.end() ? OtherSpecial : *info;
	}

	const char* MissionHudLayout::UnitName(const u32 vtable)
	{
		const auto name = std::ranges::find(UnitNames, vtable, &std::pair<u32, const char*>::first);
		return name == UnitNames.end() ? "Unit" : name->second;
	}
} // namespace AVPE
