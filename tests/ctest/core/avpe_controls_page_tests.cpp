#include "AVPE/ControlsPage.h"
#include "AVPE/MissionHudLayout.h"
#include "AVPE/NativeDrawnItems.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <optional>

namespace
{
	using AVPE::ControlsPage;
	using AVPE::GameKey;
	using AVPE::HudCommand;
	using AVPE::KeyBindings;
	using AVPE::MissionHudModel;
	using AVPE::NativeDrawnItems;
	using AVPE::NativeMenuInput::Action;
	namespace Symbol = AVPE::Symbol;

	constexpr u32 Menu = 0x01000000;
	constexpr u32 Accept = 0x01001000;
	constexpr u32 Cancel = 0x01002000;
	constexpr u32 Layout = 0x01003000;
	constexpr u32 LayoutFrame = 0x01004000;

	class ControlsPageTest : public testing::Test
	{
	protected:
		std::map<u32, u32> words{{Menu, ControlsPage::MenuVtable}, {Menu + MissionHudModel::FirstChildOffset, Accept},
			{Accept, Symbol::__vt__20GNonCursorableButton}, {Accept + ControlsPage::NameOffset, ControlsPage::AcceptName},
			{Accept + MissionHudModel::NextSiblingOffset, Cancel}, {Cancel, Symbol::__vt__20GNonCursorableButton},
			{Cancel + MissionHudModel::NextSiblingOffset, Layout}, {Layout, Symbol::__vt__18GControllerControl},
			{Layout + NativeDrawnItems::FocusFramePointerOffset, LayoutFrame}};
		AVPE::NativeInputCallbacks::Access read{
			.word = [this](const u32 address, u32* value) { *value = words[address]; return true; },
			.is_object = [](const u32 address) { return address != 0; },
			.is_address = [](const u32 address) { return address != 0; }};
		KeyBindings keys;
		ControlsPage page{keys};

		static constexpr AVPE::DisplayRect Display{0.0f, 0.0f, 1280.0f, 720.0f};

		// The middle of an action's row, as a share of the picture; without one that of the button.
		static AVPE::NormalizedPoint At(const std::optional<GameKey> action)
		{
			const auto targets = ControlsPage::Targets(Display);
			const AVPE::DisplayRect area = std::ranges::find(targets, action, &ControlsPage::Target::game)->area;
			return {(area.left + area.right) / 2560.0f, (area.top + area.bottom) / 1440.0f};
		}
	};

	TEST_F(ControlsPageTest, ThePadsPictureAndLayoutsGiveWayToTheKeys)
	{
		page.Step(read, Menu, true, std::nullopt);
		EXPECT_TRUE(page.IsShown());
		EXPECT_TRUE(page.Replaces(Menu + NativeDrawnItems::LabelNodeOffset));
		EXPECT_TRUE(page.Replaces(Accept + NativeDrawnItems::LabelNodeOffset));
		EXPECT_TRUE(page.Replaces(Layout + NativeDrawnItems::PictureNodeOffset));
		EXPECT_TRUE(page.Replaces(LayoutFrame));
		EXPECT_FALSE(page.Replaces(Cancel + NativeDrawnItems::LabelNodeOffset));
		// No pad layout is chosen unseen.
		EXPECT_EQ(page.ActionFor(Action::Activate), Action::Cancel);
		EXPECT_EQ(page.ActionFor(Action::Down), Action::Down);
	}

	TEST_F(ControlsPageTest, AControllerPlayerKeepsTheGamesPage)
	{
		page.Step(read, Menu, true, std::nullopt);
		page.Step(read, Menu, false, std::nullopt);
		EXPECT_FALSE(page.IsShown());
		EXPECT_FALSE(page.Replaces(Menu + NativeDrawnItems::LabelNodeOffset));
		EXPECT_EQ(page.ActionFor(Action::Activate), Action::Activate);
	}

	TEST_F(ControlsPageTest, AnotherMenuIsLeftAlone)
	{
		words[Menu] = Symbol::__vt__9GBaseMenu;
		page.Step(read, Menu, true, std::nullopt);
		EXPECT_FALSE(page.IsShown());
		page.Step(read, 0, true, std::nullopt);
		EXPECT_FALSE(page.IsShown());
	}

	TEST_F(ControlsPageTest, InAMissionAnotherMenuStandsForIt)
	{
		words[Menu] = Symbol::__vt__9GBaseMenu;
		page.Step(read, Menu, true, AVPE::HudFaction::Aliens);
		EXPECT_TRUE(page.IsShown());
		EXPECT_FALSE(page.Replaces(Menu + NativeDrawnItems::LabelNodeOffset));
		EXPECT_TRUE(page.Press(At(GameKey::Base), Display));
		EXPECT_TRUE(page.Key('T', false));
		EXPECT_EQ(keys.KeyOf(GameKey::Base), u32{'T'});
	}

	TEST_F(ControlsPageTest, AClickThenAKeyChangesIt)
	{
		constexpr GameKey attack = KeyBindings::For(HudCommand::Attack);
		EXPECT_FALSE(page.Press(At(attack), Display));
		EXPECT_FALSE(page.Key('T', false));
		page.Step(read, Menu, true, std::nullopt);
		EXPECT_TRUE(page.Press(At(attack), Display));
		// Neither a modifier alone nor a key with its own meaning is taken.
		EXPECT_TRUE(page.Key(KeyBindings::FirstModifier, false));
		EXPECT_TRUE(page.Key(KeyBindings::Return, false));
		EXPECT_TRUE(page.Key('T', false));
		EXPECT_EQ(keys.KeyOf(attack), u32{'T'});
		// Nothing waits any more, so a letter is not the page's.
		EXPECT_FALSE(page.Key('U', false));
		EXPECT_EQ(keys.KeyOf(attack), u32{'T'});
		EXPECT_TRUE(page.Press(At(std::nullopt), Display));
		EXPECT_EQ(keys.KeyOf(attack), u32{'A'});
	}

	TEST_F(ControlsPageTest, EscKeepsTheOldKeyThenLeaves)
	{
		page.Step(read, Menu, true, std::nullopt);
		page.Press(At(GameKey::Base), Display);
		EXPECT_TRUE(page.Key(KeyBindings::Escape, false));
		EXPECT_FALSE(page.Key(KeyBindings::Escape, false));
		EXPECT_EQ(keys.KeyOf(GameKey::Base), KeyBindings::Backspace);
	}

	TEST_F(ControlsPageTest, ArrowsAndEnterChooseToo)
	{
		page.Step(read, Menu, true, std::nullopt);
		// The first is Scroll up; nothing is above it or left of it.
		EXPECT_TRUE(page.Key(KeyBindings::Up, false));
		EXPECT_TRUE(page.Key(KeyBindings::Left, false));
		EXPECT_TRUE(page.Key(KeyBindings::Down, false));
		EXPECT_TRUE(page.Key(KeyBindings::Return, false));
		// The Enter still held does not count.
		EXPECT_TRUE(page.Key(KeyBindings::Return, true));
		EXPECT_TRUE(page.Key('K', false));
		EXPECT_EQ(keys.KeyOf(GameKey::ScrollDown), u32{'K'});
		// Down the last column to the button.
		page.Key(KeyBindings::Right, false);
		page.Key(KeyBindings::Right, false);
		for (int step = 0; step < 20; step++)
			page.Key(KeyBindings::Down, true);
		EXPECT_TRUE(page.Key(KeyBindings::Return, false));
		EXPECT_EQ(keys.KeyOf(GameKey::ScrollDown), KeyBindings::Down);
	}

	TEST_F(ControlsPageTest, TheRestOfThePanelTakesTheClickAndTheScreenDoesNot)
	{
		page.Step(read, Menu, true, std::nullopt);
		EXPECT_TRUE(page.Press({0.1f, 0.8f}, Display));
		EXPECT_FALSE(page.Press({0.5f, 0.1f}, Display));
	}

	TEST(ControlsPage, EveryActionIsListedOnceAndCanBeChosen)
	{
		const KeyBindings keys;
		std::map<GameKey, int> listed;
		for (const auto& column : ControlsPage::Columns(keys))
		{
			for (const ControlsPage::Section& section : column)
			{
				for (const ControlsPage::Row& row : section.rows)
				{
					EXPECT_FALSE(row.action.empty()) << row.key;
					if (row.game.has_value())
						listed[*row.game]++;
				}
			}
		}
		for (size_t action = 0; action < KeyBindings::Count; action++)
			EXPECT_EQ(listed[static_cast<GameKey>(action)], 1) << action;
		EXPECT_EQ(ControlsPage::Targets({0.0f, 0.0f, 1280.0f, 720.0f}).size(), KeyBindings::Count + 1);
	}
} // namespace
