#include "AVPE/ControlsPage.h"
#include "AVPE/MissionHudLayout.h"
#include "AVPE/NativeDrawnItems.h"

#include <gtest/gtest.h>

#include <map>

namespace
{
	using AVPE::ControlsPage;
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
		ControlsPage page;
	};

	TEST_F(ControlsPageTest, ThePadsPictureAndLayoutsGiveWayToTheKeys)
	{
		page.Step(read, Menu, true);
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
		page.Step(read, Menu, true);
		page.Step(read, Menu, false);
		EXPECT_FALSE(page.IsShown());
		EXPECT_FALSE(page.Replaces(Menu + NativeDrawnItems::LabelNodeOffset));
		EXPECT_EQ(page.ActionFor(Action::Activate), Action::Activate);
	}

	TEST_F(ControlsPageTest, AnotherMenuIsLeftAlone)
	{
		words[Menu] = Symbol::__vt__9GBaseMenu;
		page.Step(read, Menu, true);
		EXPECT_FALSE(page.IsShown());
		page.Step(read, 0, true);
		EXPECT_FALSE(page.IsShown());
	}

	TEST(ControlsPage, EveryOrderOfTheBarIsListedOnce)
	{
		std::map<std::string, int> listed;
		for (const auto& column : ControlsPage::Columns())
		{
			for (const ControlsPage::Section& section : column)
			{
				for (const ControlsPage::Row& row : section.rows)
				{
					EXPECT_FALSE(row.action.empty()) << row.key;
					listed[row.key]++;
				}
			}
		}
		for (const AVPE::HudCommandInfo& info : AVPE::MissionHudLayout::Commands())
			EXPECT_EQ(listed[std::string(1, info.key)], 1) << info.key;
	}
} // namespace
