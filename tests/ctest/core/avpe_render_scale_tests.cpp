#include "pcsx2-avpe/RenderScale.h"

#include <gtest/gtest.h>

namespace
{
	// Else the picture is blurred: it has fewer pixels than the screen, in width at 4K and on a 21:9 screen.
	TEST(RenderScaleTest, CoversTheWindowBothWays)
	{
		EXPECT_EQ(AVPE::RenderScale::ForSurface(640, 448), 1u);
		EXPECT_EQ(AVPE::RenderScale::ForSurface(640, 449), 2u);
		EXPECT_EQ(AVPE::RenderScale::ForSurface(1920, 1080), 3u);
		EXPECT_EQ(AVPE::RenderScale::ForSurface(3840, 2160), 6u);
		EXPECT_EQ(AVPE::RenderScale::ForSurface(3440, 1440), 6u);
		EXPECT_EQ(AVPE::RenderScale::ForSurface(800, 1280), 3u);
	}

	TEST(RenderScaleTest, StopsAtTheMaximum)
	{
		EXPECT_EQ(AVPE::RenderScale::ForSurface(20000, 20000), AVPE::RenderScale::Maximum);
	}
} // namespace
