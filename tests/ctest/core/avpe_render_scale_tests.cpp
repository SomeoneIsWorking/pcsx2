#include "pcsx2-avpe/RenderScale.h"

#include <gtest/gtest.h>

namespace
{
	TEST(RenderScaleTest, FillsTheSurfaceWithWholeMultiples)
	{
		EXPECT_EQ(AVPE::RenderScale::ForSurfaceHeight(1), 1u);
		EXPECT_EQ(AVPE::RenderScale::ForSurfaceHeight(448), 1u);
		EXPECT_EQ(AVPE::RenderScale::ForSurfaceHeight(449), 2u);
		EXPECT_EQ(AVPE::RenderScale::ForSurfaceHeight(1080), 3u);
		EXPECT_EQ(AVPE::RenderScale::ForSurfaceHeight(2160), 5u);
	}

	TEST(RenderScaleTest, StopsAtTheMaximum)
	{
		EXPECT_EQ(AVPE::RenderScale::ForSurfaceHeight(20000), AVPE::RenderScale::Maximum);
	}
} // namespace
