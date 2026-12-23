#include "AVPE/NativeMissionEnd.h"

#include <gtest/gtest.h>

#include <map>

namespace
{
	using namespace AVPE::NativeMissionEnd;

	constexpr u32 Menu = 0x01000000;
	constexpr u32 NextLevel = 0x01001000;
	constexpr u32 Replay = 0x01002000;

	u32 FirstChoice(std::map<u32, u32> words)
	{
		words[Menu + NextLevelOffset] = NextLevel;
		words[Menu + ReplayOffset] = Replay;
		words[Replay + ItemFlagsOffset] = SelectableFlag;
		AVPE::NativeProfileName::Guest guest;
		guest.read.word = [&words](const u32 address, u32* value) { *value = words[address]; return true; };
		guest.read.is_object = [](const u32 address) { return address != 0; };
		guest.write = [&words](const u32 address, const u32 value) { words[address] = value; return true; };
		ChooseFirst(guest, Menu);
		return words[Menu + FirstChoiceOffset];
	}

	TEST(NativeMissionEndTest, EnterGoesOnOrTriesAgain)
	{
		EXPECT_EQ(FirstChoice({{Menu, MenuVtable}, {NextLevel + ItemFlagsOffset, SelectableFlag}}), NextLevel);
		EXPECT_EQ(FirstChoice({{Menu, MenuVtable}}), Replay);
	}

	TEST(NativeMissionEndTest, OtherMenusKeepTheirChoice)
	{
		EXPECT_EQ(FirstChoice({}), 0u);
		EXPECT_EQ(FirstChoice({{Menu, MenuVtable}, {Menu + FirstChoiceOffset, 5}}), 5u);
	}
} // namespace
