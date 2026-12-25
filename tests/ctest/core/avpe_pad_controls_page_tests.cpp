#include "AVPE/PadControlsPage.h"

#include "AVPE/ControlsPage.h"
#include "AVPE/NativeDrawnItems.h"

#include <gtest/gtest.h>

#include <map>

namespace
{
	using AVPE::NativeDrawnItems;
	using AVPE::PadButton;
	using AVPE::PadControlsPage;
	using Stick = PadControlsPage::Stick;
	namespace Symbol = AVPE::Symbol;

	constexpr std::string_view Text = "\a082\v125 Grouping\a448\v125 Command List\a118\v155 Shift\a068\v228 Group 2\a424\v255 Select / Deselect"
									  "\a100\v326 Playfield Scroll\a330\v367 Minimap\a168\v401 Pause Menu\a330\v401 Change View\n(R3 button)";

	TEST(PadControlsPageTest, EachActionGoesToItsButton)
	{
		const PadControlsPage::Columns columns = PadControlsPage::Read(Text);
		ASSERT_EQ(columns[0].size(), 3u);
		EXPECT_EQ(columns[0][0].control.button, PadButton::L2);
		EXPECT_EQ(columns[0][0].action, "Grouping");
		EXPECT_EQ(columns[0][1].control.button, PadButton::L1);
		EXPECT_EQ(columns[0][2].control.button, PadButton::Left);
		ASSERT_EQ(columns[1].size(), 2u);
		EXPECT_EQ(columns[1][0].control.button, PadButton::R2);
		EXPECT_EQ(columns[1][1].control.button, PadButton::Cross);
		ASSERT_EQ(columns[2].size(), 4u);
		EXPECT_EQ(columns[2][0].control.stick, Stick::Left);
		EXPECT_EQ(columns[2][1].control.stick, Stick::Right);
		EXPECT_EQ(columns[2][2].control, PadControlsPage::Control{});
		EXPECT_EQ(columns[2][3].control.stick, Stick::RightDown);
		EXPECT_EQ(columns[2][3].action, "Change View");
	}

	TEST(PadControlsPageTest, ThePictureGivesWayWithAControllerOnly)
	{
		constexpr u32 Menu = 0x01000000;
		constexpr u32 Picture = 0x01001000;
		constexpr u32 Layout = 0x01002000;
		constexpr u32 Letters = 0x01003000;
		std::map<u32, u32> words{{Menu, AVPE::ControlsPage::MenuVtable}, {Menu + 0x148, Letters}, {Menu + 0x08, Picture},
			{Picture, Symbol::__vt__9GMenuItem}, {Picture + 0x10, Layout}, {Layout, Symbol::__vt__18GControllerControl}};
		for (u32 index = 0; index < Text.size(); index++)
			words[Letters + (index & ~3u)] |= static_cast<u32>(static_cast<u8>(Text[index])) << ((index & 3) * 8);
		const AVPE::NativeInputCallbacks::Access read{
			.word = [&words](const u32 address, u32* value) { *value = words[address]; return true; },
			.is_object = [](const u32 address) { return address != 0; },
			.is_address = [](const u32 address) { return address != 0; }};
		PadControlsPage page;
		page.Step(read, Menu, true);
		EXPECT_TRUE(page.Replaces(Menu + NativeDrawnItems::LabelNodeOffset));
		EXPECT_TRUE(page.Replaces(Picture + NativeDrawnItems::PictureNodeOffset));
		EXPECT_FALSE(page.Replaces(Layout + NativeDrawnItems::PictureNodeOffset));
		page.Step(read, Menu, false);
		EXPECT_FALSE(page.Replaces(Menu + NativeDrawnItems::LabelNodeOffset));
	}
} // namespace
