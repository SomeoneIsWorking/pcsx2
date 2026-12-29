#include "AVPE/MissionHud.h"
#include "AVPE/MissionHudSpecials.h"
#include "AVPE/MissionSelection.h"

#include <gtest/gtest.h>

#include <array>
#include <cstring>

#include <map>
#include <set>

namespace
{
	using AVPE::HudCommand;
	using AVPE::HudTarget;
	using AVPE::MissionHud;
	using AVPE::MissionHudLayout;
	using AVPE::MissionHudModel;
	namespace Symbol = AVPE::Symbol;

	constexpr AVPE::DisplayRect Window{160.0f, 0.0f, 1120.0f, 720.0f};
	constexpr u32 Hud = 0x01000000;
	constexpr u32 Pointer = 0x01005000;

	MissionHudModel Selected(const u32 count)
	{
		MissionHudModel model;
		model.shown = true;
		for (u32 unit = 0; unit < count; unit++)
			model.units.push_back({.object = 0x01100000 + unit * 0x1000, .handle = 0x00010001 + (unit << 16), .health = 50.0f, .max_health = 100.0f, .mover = 0x01200000, .weapon = 0x01210000});
		return model;
	}

	bool Inside(const AVPE::DisplayRect& inner, const AVPE::DisplayRect& outer)
	{
		constexpr float Slack = 0.01f;
		return inner.left >= outer.left - Slack && inner.top >= outer.top - Slack && inner.right <= outer.right + Slack &&
		       inner.bottom <= outer.bottom + Slack;
	}

	TEST(MissionHudTest, EveryPictureFitsForAnySelection)
	{
		for (u32 count = 1; count <= 40; count++)
		{
			const MissionHudModel model = Selected(count);
			const MissionHudLayout layout = MissionHudLayout::Make(Window, model);
			ASSERT_EQ(layout.units.size(), count == 1 ? 0u : count);
			for (u32 unit = 0; unit < layout.units.size(); unit++)
			{
				const AVPE::DisplayRect& tile = layout.units[unit];
				EXPECT_TRUE(Inside(tile, layout.selection)) << count << " units, unit " << unit;
				EXPECT_EQ(layout.At((tile.left + tile.right) * 0.5f, (tile.top + tile.bottom) * 0.5f, model),
					(HudTarget{HudTarget::Kind::Unit, unit}));
			}
		}
	}

	TEST(MissionHudTest, ManyPicturesHaveTheirNamesBeside)
	{
		const auto first = [](const u32 count) { return MissionHudLayout::Make(Window, Selected(count)).units.front(); };
		const AVPE::DisplayRect few = first(3);
		EXPECT_LT(few.right - few.left, few.bottom - few.top);
		const MissionHudLayout many = MissionHudLayout::Make(Window, Selected(12));
		EXPECT_GT(many.units.front().right - many.units.front().left, (many.units.front().bottom - many.units.front().top) * 1.2f);
		EXPECT_NEAR(many.units.back().bottom, many.selection.bottom, 0.01f);
	}

	TEST(MissionHudTest, OrdersHaveTheirOwnKeysAndPlaces)
	{
		std::set<char> keys;
		std::set<int> places;
		for (const AVPE::HudCommandInfo& info : MissionHudLayout::Commands())
		{
			EXPECT_TRUE(keys.insert(info.default_key).second);
			EXPECT_TRUE(places.insert(info.row * 16 + info.column).second);
			EXPECT_LT(info.column, MissionHudLayout::Columns);
			EXPECT_LT(info.row, MissionHudLayout::Rows);
			EXPECT_EQ(&MissionHudLayout::Info(info.command), &info);
		}
	}

	TEST(MissionHudTest, AnOrderAnswersOnlyWhileItIsOffered)
	{
		MissionHudModel model;
		const MissionHudLayout layout = MissionHudLayout::Make(Window, model);
		const AVPE::DisplayRect& move = layout.Cell(MissionHudLayout::Info(HudCommand::Move));
		const AVPE::DisplayRect& special = layout.Cell(MissionHudLayout::Info(HudCommand::Special));
		EXPECT_EQ(layout.At(move.left + 1.0f, move.top + 1.0f, model).kind, HudTarget::Kind::Bar);
		model = Selected(1);
		EXPECT_EQ(layout.At(move.left + 1.0f, move.top + 1.0f, model).kind, HudTarget::Kind::Order);
		EXPECT_EQ(layout.At(special.left + 1.0f, special.top + 1.0f, model).kind, HudTarget::Kind::Bar);
		model.special_item = 0x01200000;
		EXPECT_EQ(layout.At(special.left + 1.0f, special.top + 1.0f, model).kind, HudTarget::Kind::Order);
	}

	TEST(MissionHudTest, TheMinimapAndTheWorldAreTold)
	{
		MissionHudModel model = Selected(1);
		model.groups = {{{}, {1, 2, 3}, {}, {1}}};
		const MissionHudLayout layout = MissionHudLayout::Make(Window, model);
		EXPECT_EQ(layout.At(layout.minimap.left + 5.0f, layout.minimap.top + 5.0f, model).kind, HudTarget::Kind::Minimap);
		EXPECT_EQ(layout.At(600.0f, 100.0f, model).kind, HudTarget::Kind::None);
		EXPECT_EQ(layout.At(layout.groups[3].left + 1.0f, layout.groups[3].top + 1.0f, model), (HudTarget{HudTarget::Kind::Group, 3}));
		EXPECT_EQ(layout.groups[0].right, layout.groups[0].left);
	}

	TEST(MissionHudTest, WhatTheFrameCoversDoesNotAnswerTheWorld)
	{
		for (const AVPE::HudFaction faction : {AVPE::HudFaction::Marines, AVPE::HudFaction::Predators, AVPE::HudFaction::Aliens})
		{
			MissionHudModel model = Selected(1);
			model.faction = faction;
			model.groups = {{{}, {1, 2, 3}, {}, {1}}};
			const MissionHudLayout layout = MissionHudLayout::Make(Window, model);
			const float bar = layout.bar.top;
			// Both caps, 15 of their 18 units up, and not over them.
			for (const float x : {layout.map_room.left + 20.0f, layout.resources.right - 20.0f})
			{
				EXPECT_EQ(layout.At(x, bar - 15.0f, model).kind, HudTarget::Kind::Bar);
				EXPECT_EQ(layout.At(x, bar - 30.0f, model).kind, HudTarget::Kind::None);
			}
			// Between them there is only the ridge, and the tabs stand on it.
			const float middle = layout.cells[0].left - 30.0f;
			EXPECT_EQ(layout.At(middle, bar - 12.0f, model).kind, HudTarget::Kind::None);
			EXPECT_FLOAT_EQ(layout.groups[1].bottom, bar - layout.RiseAt(middle));
			EXPECT_EQ(layout.RiseAt(layout.groups[1].left), layout.RiseAt(middle));
			EXPECT_EQ(layout.At(layout.groups[1].left + 1.0f, layout.groups[1].bottom - 1.0f, model), (HudTarget{HudTarget::Kind::Group, 1}));
		}
	}

	TEST(MissionHudTest, AUnitTellsItsGroupsAndTheSelectedGroupIsKnown)
	{
		MissionHudModel model = Selected(2);
		const u32 first = model.units[0].handle;
		const u32 second = model.units[1].handle;
		model.groups = {{{second, first}, {first}, {first, second, 99}, {}}};
		EXPECT_EQ(model.GroupsOf(first), (std::vector<u32>{0, 1, 2}));
		EXPECT_EQ(model.GroupsOf(second), (std::vector<u32>{0, 2}));
		EXPECT_TRUE(model.GroupsOf(5).empty());
		EXPECT_TRUE(model.IsSelected(0));
		EXPECT_FALSE(model.IsSelected(1));
		EXPECT_FALSE(model.IsSelected(2));
		model.units.clear();
		EXPECT_FALSE(model.IsSelected(3));
	}

	TEST(MissionHudTest, AGroupIsReadFromItsArray)
	{
		constexpr u32 Player = 0x01400000;
		constexpr u32 Array = Player + MissionHudModel::GroupsOffset + 2 * MissionHudModel::GroupStride;
		std::map<u32, u32> memory{{Array, 0x01500000}, {Array + 4, 2}, {0x01500000, 7}, {0x01500004, 9}};
		AVPE::NativeInputCallbacks::Access read;
		read.word = [&memory](const u32 address, u32* const value) {
			const auto found = memory.find(address);
			if (found == memory.end())
				return false;
			*value = found->second;
			return true;
		};
		EXPECT_EQ(MissionHudModel::ReadGroup(read, Player, 2), (std::vector<u32>{7, 9}));
		memory[Array + 4] = MissionHudModel::MaxUnits + 1;
		EXPECT_TRUE(MissionHudModel::ReadGroup(read, Player, 2).empty());
	}

	TEST(MissionHudTest, GroupNumbersStayInsideTheUnitsPicture)
	{
		for (const u32 count : {2u, 40u})
		{
			const MissionHudLayout layout = MissionHudLayout::Make(Window, Selected(count));
			const auto marks = MissionHudLayout::GroupMarks(layout.units.front(), 4, layout.scale);
			ASSERT_EQ(marks.size(), 4u);
			for (const AVPE::DisplayRect& mark : marks)
				EXPECT_TRUE(Inside(mark, layout.units.front()));
			EXPECT_GE(marks[1].left, marks[0].right);
		}
	}

	TEST(MissionHudTest, OrdersCallThePointersOwnCommands)
	{
		const auto functions = [](const HudCommand command, const bool on_enemy = false, const bool first = true) {
			std::vector<u32> result;
			for (const auto& call : MissionHud::OrderCalls(command, Hud, Pointer, on_enemy, first))
				result.push_back(call.function);
			return result;
		};
		EXPECT_EQ(functions(HudCommand::Attack, true), (std::vector<u32>{Symbol::CommandAttack__11GAvPPointerFb}));
		EXPECT_EQ(functions(HudCommand::Attack, false), (std::vector<u32>{Symbol::CommandAttackMove__11GAvPPointerF7CVector}));
		EXPECT_EQ(functions(HudCommand::Waypoints).size(), 3u);
		EXPECT_EQ(functions(HudCommand::Waypoints, false, false).size(), 2u);
		EXPECT_EQ(functions(HudCommand::Gather).size(), 3u);
		const auto gather = MissionHud::GatherCall(Pointer, {1.0f, 2.0f, 3.0f}, {4.0f, 5.0f, 6.0f});
		constexpr std::array<u32, 10> message{0x7A, 0, 8, 0x3F800000, 0x40000000, 0x40400000, 0x41200000, 0x40800000, 0x40A00000, 0x40C00000};
		ASSERT_EQ(gather.buffer.size(), sizeof(message));
		EXPECT_EQ(std::memcmp(gather.buffer.data(), message.data(), sizeof(message)), 0);
		const auto away = MissionHud::OrderCalls(HudCommand::Attack, Hud, Pointer, true, true, MissionHud::Place3{1.0f, 2.0f, 3.0f});
		ASSERT_EQ(away.size(), 1u);
		EXPECT_EQ(away[0].function, Symbol::CommandAttackMove__11GAvPPointerF7CVector);
		EXPECT_EQ(away[0].buffer.size(), sizeof(MissionHud::Place3));
		EXPECT_EQ(away[0].buffer_argument, 1u);
		const auto stop = MissionHud::OrderCalls(HudCommand::Stop, Hud, Pointer, false, true);
		ASSERT_EQ(stop.size(), 1u);
		EXPECT_EQ(stop[0].buffer[0], 0x7D);
		const auto stand = MissionHud::OrderCalls(HudCommand::StandGround, Hud, Pointer, false, true);
		ASSERT_EQ(stand.size(), 1u);
		EXPECT_EQ(stand[0].arguments[1], 2u);
	}

	constexpr AVPE::MissionSelection::Owners SelectionOwners{.hud = Hud, .pointer = Pointer, .player = 0x01400000, .deselect = 0x001B4B10, .add_select = 0x001B4F00};

	TEST(MissionHudTest, SelectingReplacesTheSelectionAndRefreshesTheMenu)
	{
		const auto calls = AVPE::MissionSelection::SelectCalls({7, 9}, SelectionOwners);
		ASSERT_EQ(calls.size(), 4u);
		EXPECT_EQ(calls[0].function, 0x001B4B10u);
		EXPECT_EQ(calls[2].arguments[1], 9u);
		EXPECT_EQ(calls[3].function, Symbol::Refresh__11GInGameMenuFv);
	}

	TEST(MissionHudTest, TheArmyIsWhatFightsAndMoves)
	{
		namespace Selection = AVPE::MissionSelection;
		constexpr u32 Player = 0x01400000;
		std::map<u32, u32> words;
		u32 last = Player + Selection::UnitsOffset;
		const auto add = [&](const u32 number, const u32 vtable, const u32 mover) {
			const u32 entry = 0x01500000 + number * 0x10;
			const u32 unit = 0x01600000 + number * 0x1000;
			words[last] = entry;
			last = entry + Selection::EntryNextOffset;
			words[entry + Selection::EntryUnitOffset] = unit;
			words[unit] = vtable;
			words[unit + MissionHudModel::MoverOffset] = mover;
			words[unit + MissionHudModel::ObjectHandleOffset] = number;
			return unit;
		};
		add(1, Symbol::__vt__13GAlienWarrior, 1);
		add(2, Symbol::__vt__11GAlienDrone, 1);
		add(3, Symbol::__vt__6GQueen, 1);
		// An egg, say.
		add(4, 0x0035A000, 0);
		words[add(5, Symbol::__vt__13GAlienWarrior, 1) + 0x268] = 0x01000000;
		// A mark beside those that matter.
		words[add(6, Symbol::__vt__13GAlienWarrior, 1) + 0x888] = 0x01000000;
		words[add(7, Symbol::__vt__13GAlienWarrior, 1) + 0x888] = 0x00010000;
		const AVPE::NativeInputCallbacks::Access read{
			.word = [&words](const u32 address, u32* value) { *value = words[address]; return true; },
			.is_object = [](const u32 address) { return address != 0; },
			.is_address = [](const u32 address) { return address != 0; }};
		EXPECT_EQ(Selection::ArmyOf(read, Player), (std::vector<u32>{1, 6}));
	}

	TEST(MissionHudTest, AddingToAGroupKeepsTheSelection)
	{
		const auto functions = [](const std::vector<u32>& selected, const std::vector<u32>& members) {
			std::vector<std::pair<u32, u64>> result;
			for (const auto& call : AVPE::MissionSelection::AddToGroupCalls(selected, members, 2, SelectionOwners))
				result.emplace_back(call.function, call.arguments[1]);
			return result;
		};
		constexpr u32 Create = Symbol::CreateGroup__14GPlayerManagerFi;
		EXPECT_EQ(functions({7}, {}), (std::vector<std::pair<u32, u64>>{{Create, 2}}));
		EXPECT_EQ(functions({7}, {7, 9}),
			(std::vector<std::pair<u32, u64>>{{SelectionOwners.add_select, 9}, {Create, 2}, {SelectionOwners.deselect, 0},
				{SelectionOwners.add_select, 7}, {Symbol::Refresh__11GInGameMenuFv, 0}}));
	}

	using AVPE::MissionHudShop;
	using Refusal = MissionHudShop::Refusal;

	MissionHudModel WithBase()
	{
		MissionHudModel model;
		model.shown = true;
		model.base = 0x01300000;
		model.credits = 100.0f;
		model.unit_count = 10;
		model.unit_cap = 16;
		model.techs = {{.id = MissionHudModel::NameCrc("GMarineMedic"), .enabled = true}, {.id = MissionHudModel::NameCrc("GMarineInfantry"), .enabled = true, .upgradable = true},
			{.id = MissionHudModel::NameCrc("GMarinePyro")}};
		return model;
	}

	MissionHudShop Opened(const MissionHudModel& model, const u32 count = 2)
	{
		MissionHudShop shop{.open = true};
		for (u32 item = 0; item < count; item++)
			shop.items.push_back({.good = {.id = model.techs[item % 2].id, .name = item == 3 ? "" : "Unit"}, .cost = 30, .supply = 2, .upgrade_cost = 50, .upgradable = item % 2 == 1});
		return shop;
	}

	TEST(MissionHudTest, ReinforcementsNeedACommTechButNoSelection)
	{
		MissionHudModel model = WithBase();
		EXPECT_TRUE(MissionHudLayout::Offers(model, HudCommand::Reinforce));
		EXPECT_FALSE(MissionHudLayout::Offers(model, HudCommand::Move));
		model.base = 0;
		EXPECT_FALSE(MissionHudLayout::Offers(model, HudCommand::Reinforce));
	}

	TEST(MissionHudTest, TheShopKeepsTheUplinksRules)
	{
		MissionHudModel model = WithBase();
		MissionHudShop shop = Opened(model);
		EXPECT_EQ(shop.CanSend(model), Refusal::Empty);
		EXPECT_TRUE(MissionHudShop::IsEnabled(model, model.techs[0].id));
		EXPECT_FALSE(MissionHudShop::IsEnabled(model, model.techs[2].id));
		EXPECT_TRUE(MissionHudShop::IsEnabled(model, 1));
		shop.chosen = {0, 1};
		EXPECT_EQ(shop.Cost(), 60u);
		EXPECT_EQ(shop.Supply(), 4u);
		EXPECT_EQ(shop.CanSend(model), Refusal::None);
		EXPECT_EQ(shop.CanChoose(model, 0), Refusal::None);
		EXPECT_EQ(shop.CanUpgrade(model, 1), Refusal::Credits);
		model.supply_underway = 1;
		EXPECT_EQ(shop.CanChoose(model, 0), Refusal::Supply);
		model.credits = 80.0f;
		EXPECT_EQ(shop.CanChoose(model, 0), Refusal::Credits);
		model.dropship_underway = true;
		EXPECT_EQ(shop.CanSend(model), Refusal::Underway);
		shop.chosen.assign(MissionHudShop::MostUnits, 0);
		EXPECT_EQ(shop.CanChoose(model, 0), Refusal::Full);
	}

	TEST(MissionHudTest, AUnitsSecondSpecialHasItsOwnButton)
	{
		MissionHudModel model = WithBase();
		model.units.push_back({.object = 0x01310000});
		model.special_item = 0x01200000;
		const auto offers = [&](const char* const name) {
			model.special_name = MissionHudModel::NameCrc(name);
			return std::pair{MissionHudLayout::Offers(model, HudCommand::Special), MissionHudLayout::Offers(model, HudCommand::ShiftedSpecial)};
		};
		EXPECT_EQ(offers("MarineCommTech_SpecialButton"), (std::pair{false, false}));
		EXPECT_EQ(offers("AlienQueen_SpecialButton"), (std::pair{false, true}));
		EXPECT_EQ(offers("PredatorBasic_SpecialButton"), (std::pair{true, true}));
		EXPECT_EQ(offers("AlienWorker_SpecialButton"), (std::pair{true, false}));
		EXPECT_EQ(offers("AlienPraetorian_SpecialButton"), (std::pair{true, true}));
		model.base = 0;
		EXPECT_EQ(offers("AlienPraetorian_SpecialButton"), (std::pair{true, false}));
		EXPECT_EQ(offers("Unknown"), (std::pair{true, false}));
	}

	TEST(MissionHudTest, OnlyOrdersThatOneOfTheUnitsCanFollowAreThere)
	{
		MissionHudModel model = WithBase();
		const auto offers = [&] {
			return std::array{MissionHudLayout::Offers(model, HudCommand::Move), MissionHudLayout::Offers(model, HudCommand::Patrol),
				MissionHudLayout::Offers(model, HudCommand::Attack), MissionHudLayout::Offers(model, HudCommand::NoAttack), MissionHudLayout::Offers(model, HudCommand::Stop)};
		};
		// A machine that is set up, then with it an egg, then a drone.
		model.units.push_back({.object = 0x01310000});
		EXPECT_EQ(offers(), (std::array{false, false, false, false, false}));
		model.units.push_back({.object = 0x01320000, .weapon = 0x01321000});
		EXPECT_EQ(offers(), (std::array{false, false, true, true, true}));
		model.units.push_back({.object = 0x01330000, .mover = 0x01331000, .weapon = 0x01332000});
		EXPECT_EQ(offers(), (std::array{true, true, true, true, true}));
	}

	TEST(MissionHudTest, ASpecialNeedsTheMoneyForOneUnit)
	{
		MissionHudModel model = WithBase();
		model.units.assign(2, {.object = 0x01310000});
		model.special_item = 0x01200000;
		model.special_name = MissionHudModel::NameCrc("AlienPraetorian_SpecialButton");
		model.special_cost = 700;
		model.shifted_special_cost = 1200;
		const auto can_pay = [&](const float credits) {
			model.credits = credits;
			return std::pair{AVPE::MissionHudSpecials::CanPay(model, false), AVPE::MissionHudSpecials::CanPay(model, true)};
		};
		EXPECT_EQ(can_pay(699.0f), (std::pair{false, false}));
		EXPECT_EQ(can_pay(700.0f), (std::pair{true, false}));
		EXPECT_EQ(can_pay(1200.0f), (std::pair{true, true}));
		// Two eggs at 300 each.
		model.special_name = MissionHudModel::NameCrc("AlienEgg_SpecialButton");
		model.special_cost = 0;
		model.shifted_special_cost = 600;
		EXPECT_EQ(can_pay(299.0f), (std::pair{true, false}));
		EXPECT_EQ(can_pay(300.0f), (std::pair{true, true}));
	}

	TEST(MissionHudTest, AliensOnlyBuyUpgrades)
	{
		MissionHudModel model = WithBase();
		MissionHudShop shop = Opened(model);
		shop.upgrades_only = true;
		EXPECT_EQ(shop.CanChoose(model, 0), Refusal::Locked);
		const MissionHudLayout layout = MissionHudLayout::Make(Window, model, shop);
		const auto at = [&](const AVPE::DisplayRect& place) {
			return layout.At((place.left + place.right) * 0.5f, (place.top + place.bottom) * 0.5f, model);
		};
		EXPECT_EQ(at(layout.cells[0]), (HudTarget{HudTarget::Kind::Offer, 0}));
		EXPECT_EQ(at(layout.cells[1]), (HudTarget{HudTarget::Kind::Upgrade, 1}));
		EXPECT_EQ(layout.ForShopKey('W', false), (HudTarget{HudTarget::Kind::Upgrade, 1}));
		EXPECT_EQ(at(layout.close).kind, HudTarget::Kind::Close);
		EXPECT_EQ(layout.send, AVPE::DisplayRect{});
		shop.items[1].upgraded = true;
		EXPECT_EQ(shop.CanChoose(model, 1), Refusal::Done);
	}

	TEST(MissionHudTest, EveryShopTileAnswersToItsPlaceAndKey)
	{
		const MissionHudModel model = WithBase();
		for (const u32 count : {1u, 2u, 10u, 12u})
		{
			const MissionHudShop shop = Opened(model, count);
			const MissionHudLayout layout = MissionHudLayout::Make(Window, model, shop);
			ASSERT_EQ(layout.offers.size(), count);
			const auto at = [&](const AVPE::DisplayRect& place) {
				return layout.At((place.left + place.right) * 0.5f, (place.top + place.bottom) * 0.5f, model);
			};
			for (u32 item = 0; item < count; item++)
			{
				const auto kind = item == 3 ? HudTarget::Kind::Upgrade : HudTarget::Kind::Offer;
				EXPECT_EQ(layout.At(layout.cells[item].left + 2.0f, layout.cells[item].top + 2.0f, model), (HudTarget{kind, item}));
				EXPECT_EQ(layout.ForShopKey(MissionHudLayout::CellKey(item), false), (HudTarget{kind, item}));
			}
			for (u32 place = 0; place < layout.chosen.size(); place++)
			{
				EXPECT_TRUE(Inside(layout.chosen[place], layout.selection));
				EXPECT_EQ(at(layout.chosen[place]), (HudTarget{HudTarget::Kind::Chosen, place}));
			}
			EXPECT_EQ(at(layout.send).kind, HudTarget::Kind::Send);
			EXPECT_EQ(at(layout.close).kind, HudTarget::Kind::Close);
			EXPECT_TRUE(Inside(layout.close, layout.selection));
			EXPECT_EQ(layout.ForShopKey('Q', true), HudTarget{});
			if (count >= 2)
			{
				EXPECT_EQ(at(layout.upgrades[1]), (HudTarget{HudTarget::Kind::Upgrade, 1}));
				EXPECT_EQ(layout.ForShopKey('W', true), (HudTarget{HudTarget::Kind::Upgrade, 1}));
			}
		}
	}

	TEST(MissionHudTest, TheGoodsAreFoundUnderTheUnitsMenu)
	{
		constexpr u32 Unit = 0x01000000, Menu = 0x01001000, Button = 0x01002000, Inner = 0x01003000, Words = 0x01004000;
		const auto crc = MissionHudModel::NameCrc;
		std::map<u32, u32> memory{{Unit + AVPE::MissionHudGoods::UnitMenuOffset, Menu}};
		const auto object = [&memory](const u32 at, const u32 type, const std::vector<std::pair<u32, u32>>& fields) {
			memory[at] = Symbol::__vt__17CEmbeddedFillData;
			memory[at + 4] = type;
			memory[at + 12] = at + 0x20;
			u32 field = at + 0x20;
			for (const auto& [name, value] : fields)
			{
				memory[field] = name;
				memory[field + 4] = 0x01000004;
				memory[field + 8] = value;
				field += 12;
			}
			memory[field] = 0;
		};
		object(Menu, crc("GOrderingMenu"), {{0x1234, 7}, {crc(""), Button}});
		object(Button, crc("GOrderingButton"), {{crc(""), Inner}, {crc("pTipHeading"), Words}, {crc("CreateId"), crc("GMarineMedic")}});
		object(Inner, crc("GUpgradeButton"), {{crc("pTipHeading"), Words + 8}, {crc("Cost"), 60}});
		memory[Words] = 0x6964654D; // "Medi"
		memory[Words + 4] = 0x00000063; // "c"
		memory[Words + 8] = 0x0074694B; // "Kit"
		const AVPE::NativeInputCallbacks::Access read{
			.word = [&memory](const u32 address, u32* const value) {
				const auto found = memory.find(address);
				*value = found == memory.end() ? 0 : found->second;
				return found != memory.end(); },
			.is_address = [](const u32 address) { return address >= 0x00100000 && address < 0x02000000; },
		};
		const auto goods = AVPE::MissionHudGoods::Read(read, Unit);
		ASSERT_EQ(goods.size(), 1u);
		EXPECT_EQ(goods[0].id, crc("GMarineMedic"));
		EXPECT_EQ(goods[0].name, "Medic");
		EXPECT_EQ(goods[0].upgrade_name, "Kit");
		EXPECT_EQ(goods[0].upgrade_cost, 60u);
	}

	TEST(MissionHudTest, AnUpgradeIsPaidAfterEveryUnitHasIt)
	{
		const auto calls = MissionHud::UpgradeCalls({{.function = 0x0020E060}}, false, 7, 50, 0x01400000);
		ASSERT_EQ(calls.size(), 3u);
		EXPECT_EQ(calls[1].function, Symbol::Upgrade__10GxTechTreeFUib);
		EXPECT_EQ(calls[1].arguments[1], 1u);
		// A class id with its top bit set, as the guest holds it in a register.
		EXPECT_EQ(MissionHud::UpgradeCalls({}, false, 0xF2A8BDE2, 50, 0x01400000)[0].arguments[0], 0xFFFFFFFFF2A8BDE2u);
		EXPECT_EQ(calls[2].function, Symbol::DecResources__14GPlayerManagerFf);
		EXPECT_EQ(calls[2].float_argument, 50.0f);
		// Vision is worked out from the mark.
		EXPECT_EQ(MissionHud::UpgradeCalls({{.function = 0x001D3F20}}, true, 7, 50, 0x01400000)[0].function, Symbol::Upgrade__10GxTechTreeFUib);
	}

	TEST(AVPEMissionHud, AUnitIsNamedByItsOwnNameAndAnEnhancedAlienByItsOther)
	{
		using AVPE::MissionHudModel;
		constexpr u32 unit = 0x01000000;
		constexpr u32 vtable = 0x00340000;
		constexpr u32 name = 0x01100000;
		constexpr u32 enhanced_name = 0x01100100;
		std::map<u32, u32> words{{unit, vtable}, {unit + MissionHudModel::NameOffset, name},
			{unit + MissionHudModel::EnhancedNameOffset, enhanced_name}, {name, 0x6E6F7244}, {name + 4, 0x65}, {enhanced_name, 0x786157}};
		const AVPE::NativeInputCallbacks::Access read{
			.word = [&](const u32 address, u32* value) { *value = words[address]; return true; },
			.is_object = [](const u32 address) { return address != 0; },
			.is_address = [](const u32 address) { return address != 0; }};
		EXPECT_EQ(MissionHudModel::ReadUnitName(read, unit), "Drone");
		// The mark means that only for an adult Alien.
		words[unit + MissionHudModel::EnhancedOffset] = 0x3F800000;
		EXPECT_EQ(MissionHudModel::ReadUnitName(read, unit), "Drone");
		words[vtable + MissionHudModel::EnhancedVirtual] = AVPE::Symbol::IsCysticallyEnhanced__11GAdultAlienFv;
		EXPECT_EQ(MissionHudModel::ReadUnitName(read, unit), "Wax");
	}

	TEST(AVPEMissionHud, EnergyAndCreditsAreShownForTheUnitsThatHaveThem)
	{
		constexpr u32 unit = 0x01000000;
		constexpr u32 vtable = 0x00340000;
		constexpr u32 fifty = 0x42480000;
		constexpr u32 hundred = 0x42C80000;
		std::map<u32, u32> words{{unit, vtable}, {unit + MissionHudModel::PredatorEnergyOffsets[0], fifty},
			{unit + MissionHudModel::PredatorEnergyOffsets[1], hundred}, {unit + MissionHudModel::AtmoCreditsOffsets[0], hundred},
			{unit + MissionHudModel::AtmoCreditsOffsets[1], hundred}};
		const AVPE::NativeInputCallbacks::Access read{
			.word = [&](const u32 address, u32* value) { *value = words[address]; return true; },
			.is_object = [](const u32 address) { return address != 0; },
			.is_address = [](const u32 address) { return address != 0; }};
		EXPECT_FALSE(MissionHudModel::ReadReserve(read, unit));
		words[vtable + MissionHudModel::RechargeVirtual] = Symbol::RechargeBattery__9GPredatorFf;
		const auto energy = MissionHudModel::ReadReserve(read, unit);
		ASSERT_TRUE(energy);
		EXPECT_STREQ(energy->label, "Energy");
		EXPECT_EQ(energy->amount, 50.0f);
		EXPECT_EQ(energy->most, 100.0f);
		words[unit] = Symbol::__vt__15GAtmosProcessor;
		const auto credits = MissionHudModel::ReadReserve(read, unit);
		ASSERT_TRUE(credits);
		EXPECT_STREQ(credits->label, "Credits");
		// One without any, as a Shrine before its energy is set up.
		words[unit] = Symbol::__vt__12GSkullKeeper;
		EXPECT_FALSE(MissionHudModel::ReadReserve(read, unit));
	}
} // namespace
