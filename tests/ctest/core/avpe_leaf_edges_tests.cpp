#include "AVPE/LeafEdges.h"

#include <gtest/gtest.h>

namespace
{
	using namespace AVPE;

	constexpr int LeafAlpha = 124;

	GIFRegTEST LeafTest()
	{
		GIFRegTEST test{};
		test.ATE = 1;
		test.ATST = ATST_GREATER;
		test.AREF = LeafEdges::Half;
		test.AFAIL = AFAIL_FB_ONLY;
		return test;
	}

	GIFRegALPHA LeafBlend()
	{
		GIFRegALPHA blend{};
		blend.B = 1;
		blend.D = 1;
		return blend;
	}

	TEST(LeafEdges, LeavesAreKnownByHowTheGameTestsThem)
	{
		EXPECT_TRUE(LeafEdges::AreIn(LeafTest(), LeafBlend(), LeafAlpha));
	}

	TEST(LeafEdges, APlantThatFadesKeepsTheGamesEdges)
	{
		EXPECT_FALSE(LeafEdges::AreIn(LeafTest(), LeafBlend(), 100));
	}

	TEST(LeafEdges, OtherDrawsAreNoLeaves)
	{
		GIFRegTEST discards = LeafTest();
		discards.AFAIL = AFAIL_KEEP;
		EXPECT_FALSE(LeafEdges::AreIn(discards, LeafBlend(), LeafAlpha));
		GIFRegTEST solid = LeafTest();
		solid.AREF = 127;
		EXPECT_FALSE(LeafEdges::AreIn(solid, LeafBlend(), LeafAlpha));
		GIFRegALPHA glow = LeafBlend();
		glow.B = 2;
		EXPECT_FALSE(LeafEdges::AreIn(LeafTest(), glow, LeafAlpha));
	}
} // namespace
