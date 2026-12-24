#include "AVPE/DrawListWait.h"

#include <gtest/gtest.h>

#include <map>

namespace
{
	using AVPE::DrawListWait;

	TEST(DrawListWait, TheEndOfAFrameIsTheWaitForItsTransfers)
	{
		std::map<u32, u32> written;
		DrawListWait::Install([&written](const u32 address, const u32 word) { written[address] = word; });
		// daddu $a0, $zero, $zero and j sceGsSyncPath, whose delay slot gives the stack back.
		EXPECT_EQ(written, (std::map<u32, u32>{{0x001791E0, 0x0000202D}, {0x00179204, 0x080AA8C0}}));
	}

	TEST(DrawListWait, OnlyItsLoopsPassTheTime)
	{
		EXPECT_TRUE(DrawListWait::IsWaitLoop(0x002AA338));
		EXPECT_TRUE(DrawListWait::IsWaitLoop(0x002AA438));
		EXPECT_FALSE(DrawListWait::IsWaitLoop(0x002AA300));
	}
} // namespace
