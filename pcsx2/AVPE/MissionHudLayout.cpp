// The orders and the places of everything on the PC mission HUD. Fork-local.

#include "AVPE/MissionHudLayout.h"

#include "AVPE/MissionHudTheme.h"

#include <algorithm>
#include <cmath>
#include <string_view>
#include <utility>

namespace AVPE
{
	namespace
	{
		// The left of the grid's rows lies under the left hand, as in a grid-hotkey RTS.
		constexpr std::array<HudCommandInfo, 14> CommandTable{{
			{HudCommand::Move, 'M', 0, 0, true, "Move", "Click a place. A right click does the same."},
			{HudCommand::Attack, 'A', 1, 0, true, "Attack", "Click an enemy, or a place to fight on the way to."},
			{HudCommand::Patrol, 'P', 2, 0, true, "Patrol", "Click a place. The units walk between it and here."},
			{HudCommand::Follow, 'F', 3, 0, true, "Follow", "Click a unit to stay with and guard."},
			{HudCommand::Waypoints, 'W', 4, 0, true, "Waypoints", "Click each place in turn, then right-click to go."},
			{HudCommand::Aggressive, 'Z', 0, 1, false, "Aggressive", "Attack and chase every enemy in sight."},
			{HudCommand::Defensive, 'X', 1, 1, false, "Defensive", "Attack enemies that come near, then return."},
			{HudCommand::StandGround, 'C', 2, 1, false, "Stand Ground", "Attack without leaving this place."},
			{HudCommand::NoAttack, 'V', 3, 1, false, "No Attack", "Hold fire."},
			{HudCommand::Stop, 'S', 4, 1, false, "Stop", "Drop every order and stay here."},
			{HudCommand::Gather, 'G', 2, 2, true, "Gather", ""},
			{HudCommand::Special, 'Q', 0, 2, false, "", ""},
			{HudCommand::ShiftedSpecial, 'E', 1, 2, false, "", ""},
			{HudCommand::Reinforce, 'R', 4, 2, false, "", ""},
		}};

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

		// Adults only, as the console's Gather button has it.
		bool CanGather(const u32 vtable)
		{
			constexpr std::array<std::string_view, 11> Others{"Egg", "Egg Sac", "Facehugger", "Burster", "Hive Node", "Cocoon",
				"Shrine", "PredGun", "Cloaker", "Structure", "Unit"};
			return std::ranges::find(Others, std::string_view(MissionHudLayout::UnitName(vtable))) == Others.end();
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
		constexpr float HeaderHeight = 26.0f;
		constexpr float TileAspect = 1.2f;
		// In units: a tile with its name below the picture, and one with it beside.
		constexpr float NarrowestTall = 72.0f;
		constexpr float NarrowestWide = 88.0f;
		constexpr float WidestWide = 150.0f;
		constexpr u32 MostWideRows = 3;
		// Where there is height left.
		constexpr float TallestAspect = 1.5f;
		constexpr float TileGap = 6.0f;
		constexpr float LargestTile = 95.0f;
		// Of the well from the minimap and from the grid, and of what is in it from its edges.
		constexpr float WellLeft = 16.0f;
		constexpr float WellRight = 14.0f;
		constexpr float WellInset = 8.0f;
		constexpr float WellTop = 6.0f;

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
		layout.well = {layout.map_room.right + WellLeft * s, top, grid_left - WellRight * s, top + MapSize * s};
		layout.selection = {layout.well.left + WellInset * s, top + WellTop * s, layout.well.right - WellInset * s, top + (MapSize - WellTop) * s};
		const MissionHudTheme& theme = MissionHudTheme::Of(model.faction);
		layout.faction = model.faction;
		layout.left_foot = display.left + theme.left_foot * s;
		layout.right_foot = grid_left - theme.right_foot * s;

		const float width = layout.selection.right - layout.selection.left;
		const float height = layout.selection.bottom - layout.selection.top - HeaderHeight * s;
		const u32 count = shop.open ? 0 : static_cast<u32>(model.units.size());
		if (count > 1 && width > 0.0f)
		{
			const auto place = [&](const u32 columns, const float tile_width, const float tile_height) {
				for (u32 unit = 0; unit < count; unit++)
				{
					const float left = layout.selection.left + static_cast<float>(unit % columns) * (tile_width + TileGap * s);
					const float tile_top = layout.selection.top + HeaderHeight * s + static_cast<float>(unit / columns) * (tile_height + TileGap * s);
					layout.units.push_back({left, tile_top, left + tile_width, tile_top + tile_height});
				}
			};
			const auto width_of = [&](const u32 columns) { return (width - static_cast<float>(columns - 1) * TileGap * s) / static_cast<float>(columns); };
			// When one row leaves no room for the names, they stand beside the pictures.
			for (u32 rows = 2; rows <= MostWideRows && width_of(count) < NarrowestTall * s; rows++)
			{
				const u32 columns = (count + rows - 1) / rows;
				if (width_of(columns) < NarrowestWide * s)
					continue;
				place(columns, std::min(width_of(columns), WidestWide * s), (height - static_cast<float>(rows - 1) * TileGap * s) / static_cast<float>(rows));
				break;
			}
			// Else the fewest rows whose tiles all fit.
			for (u32 rows = 1; layout.units.empty() && rows <= count; rows++)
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
				const float tile_height = std::min(tile_width * TallestAspect,
					(height - static_cast<float>(rows - 1) * TileGap * s) / static_cast<float>(rows));
				place(columns, tile_width, tile_height);
				break;
			}
		}

		if (shop.open)
			layout.PlaceShop(shop);

		float tab = layout.left_foot + WellInset * s;
		const float tab_bottom = layout.bar.top - theme.ridge * s;
		for (size_t group = 0; group < model.groups.size(); group++)
		{
			if (model.groups[group].empty())
				continue;
			layout.groups[group] = {tab, tab_bottom - TabHeight * s, tab + TabWidth * s, tab_bottom};
			tab += (TabWidth + CellGap) * s;
		}
		return layout;
	}

	float MissionHudLayout::RiseAt(const float x) const
	{
		if (x < bar.left || x >= bar.right)
			return 0.0f;
		const MissionHudTheme& theme = MissionHudTheme::Of(faction);
		return std::max({theme.ridge, theme.CapRise((left_foot - x) / scale), theme.CapRise((x - right_foot) / scale)}) * scale;
	}

	std::vector<DisplayRect> MissionHudLayout::GroupMarks(const DisplayRect& tile, const size_t count, const float scale)
	{
		constexpr float Size = 17.0f;
		constexpr float Edge = 3.0f;
		constexpr size_t Most = std::tuple_size_v<decltype(MissionHudModel::groups)>;
		const float size = std::min(Size * scale, (tile.right - tile.left - 2.0f * Edge * scale) / static_cast<float>(Most));
		std::vector<DisplayRect> marks;
		for (size_t mark = 0; mark < count; mark++)
		{
			const float left = tile.left + Edge * scale + static_cast<float>(mark) * size;
			const float top = tile.top + Edge * scale;
			marks.push_back({left, top, left + size, top + size});
		}
		return marks;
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
			const bool upgrade = shop.items[item].OffersUpgrade();
			if (shop.Orders(item) || (!upgrade && shop.items[item].good.IsUnit()))
				offers[item] = cell;
			if (!upgrade)
				continue;
			upgrades[item] = cell;
			if (shop.Orders(item))
			{
				upgrades[item].left = std::lerp(cell.right, cell.left, UpgradeShare);
				upgrades[item].top = std::lerp(cell.bottom, cell.top, UpgradeShare);
			}
		}

		const float s = scale;
		const float slot = std::min({LargestSlot * s,
			(selection.right - selection.left - static_cast<float>(chosen.size() - 1) * Gap * s) / static_cast<float>(chosen.size()),
			selection.bottom - selection.top - (HeaderHeight + ButtonHeight + 2.0f * Gap) * s});
		if (shop.upgrades_only)
		{
			close = {selection.left, selection.bottom - ButtonHeight * s, selection.left + CloseWidth * s, selection.bottom};
			return;
		}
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
			return {y < bar.top && y >= bar.top - RiseAt(x) ? HudTarget::Kind::Bar : HudTarget::Kind::None, 0};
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
		const auto one_has = [&model](const u32 MissionHudUnit::* const part) {
			return std::ranges::any_of(model.units, [part](const MissionHudUnit& unit) { return unit.*part != 0; });
		};
		switch (command)
		{
			case HudCommand::Reinforce:
				return MissionHudShop::Offered(model);
			case HudCommand::Special:
			case HudCommand::ShiftedSpecial:
				return MissionHudSpecials::Find(model, command == HudCommand::ShiftedSpecial) != nullptr;
			case HudCommand::Gather:
				return model.faction != HudFaction::Marines && std::ranges::any_of(model.units, CanGather, &MissionHudUnit::vtable);
			case HudCommand::Move:
			case HudCommand::Patrol:
			case HudCommand::Follow:
			case HudCommand::Waypoints:
				return one_has(&MissionHudUnit::mover);
			case HudCommand::Attack:
			case HudCommand::Aggressive:
			case HudCommand::Defensive:
			case HudCommand::StandGround:
			case HudCommand::NoAttack:
				return one_has(&MissionHudUnit::weapon);
			case HudCommand::Stop:
				return one_has(&MissionHudUnit::mover) || one_has(&MissionHudUnit::weapon);
		}
		return false;
	}

	HudSpecialInfo MissionHudLayout::Shop(const HudFaction faction)
	{
		if (faction == HudFaction::Aliens)
			return {"Upgrades", "Make every unit of a kind stronger, for credits."};
		return {"Reinforcements", "Order units and upgrades for credits."};
	}

	const char* MissionHudLayout::GatherHint(const HudFaction faction)
	{
		return faction == HudFaction::Aliens ? "Click the bodies, then where to bring them." : "Click a place to take the skulls there.";
	}

	const char* MissionHudLayout::UnitName(const u32 vtable)
	{
		const auto name = std::ranges::find(UnitNames, vtable, &std::pair<u32, const char*>::first);
		return name == UnitNames.end() ? "Unit" : name->second;
	}
} // namespace AVPE
