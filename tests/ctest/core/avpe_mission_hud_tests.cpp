#include "AVPE/MissionHud.h"

#include <gtest/gtest.h>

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
			model.units.push_back({.object = 0x01100000 + unit * 0x1000, .handle = 0x00010001 + (unit << 16), .health = 50.0f, .max_health = 100.0f});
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

	TEST(MissionHudTest, OrdersHaveTheirOwnKeysAndPlaces)
	{
		std::set<char> keys;
		std::set<int> places;
		for (const AVPE::HudCommandInfo& info : MissionHudLayout::Commands())
		{
			EXPECT_TRUE(keys.insert(info.key).second);
			EXPECT_TRUE(places.insert(info.row * 16 + info.column).second);
			EXPECT_LT(info.column, MissionHudLayout::Columns);
			EXPECT_LT(info.row, MissionHudLayout::Rows);
			EXPECT_EQ(MissionHudLayout::ForKey(info.key), &info);
			EXPECT_EQ(MissionHudLayout::Info(info.command).key, info.key);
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
		model.groups = {0, 3, 0, 1};
		const MissionHudLayout layout = MissionHudLayout::Make(Window, model);
		EXPECT_EQ(layout.At(layout.minimap.left + 5.0f, layout.minimap.top + 5.0f, model).kind, HudTarget::Kind::Minimap);
		EXPECT_EQ(layout.At(600.0f, 100.0f, model).kind, HudTarget::Kind::None);
		EXPECT_EQ(layout.At(layout.groups[3].left + 1.0f, layout.groups[3].top + 1.0f, model), (HudTarget{HudTarget::Kind::Group, 3}));
		EXPECT_EQ(layout.groups[0].right, layout.groups[0].left);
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
		const auto stand = MissionHud::OrderCalls(HudCommand::StandGround, Hud, Pointer, false, true);
		ASSERT_EQ(stand.size(), 1u);
		EXPECT_EQ(stand[0].arguments[1], 2u);
	}

	TEST(MissionHudTest, SelectingReplacesTheSelectionAndRefreshesTheMenu)
	{
		const auto calls = MissionHud::SelectCalls({7, 9}, Hud, Pointer, 0x001B4B10, 0x001B4F00);
		ASSERT_EQ(calls.size(), 4u);
		EXPECT_EQ(calls[0].function, 0x001B4B10u);
		EXPECT_EQ(calls[2].arguments[1], 9u);
		EXPECT_EQ(calls[3].function, Symbol::Refresh__11GInGameMenuFv);
	}
} // namespace
