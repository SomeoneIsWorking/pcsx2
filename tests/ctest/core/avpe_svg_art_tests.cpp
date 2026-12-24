#include "AVPE/SvgArt.h"

#include <gtest/gtest.h>

namespace
{
	TEST(SvgArtTest, ADrawingIsRasterizedAtItsScale)
	{
		constexpr std::string_view Half = R"(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 4 2" width="4" height="2"><path d="M0 0H2V2H0Z" fill="#ff8000" fill-opacity="0.5"/></svg>)";
		const std::optional<AVPE::SvgArt::Pixels> pixels = AVPE::SvgArt::Rasterize(Half, 1.5f);
		ASSERT_TRUE(pixels.has_value());
		EXPECT_EQ(pixels->width, 6);
		EXPECT_EQ(pixels->height, 3);
		// The colour itself, not what is left of it at half strength.
		const u32 painted = pixels->data[0];
		EXPECT_NEAR(painted & 0xFF, 0xFF, 2);
		EXPECT_NEAR((painted >> 8) & 0xFF, 0x80, 2);
		EXPECT_NEAR(painted >> 24, 0x80, 1);
		EXPECT_EQ(pixels->data[5], 0u);
	}

	TEST(SvgArtTest, WhatIsNoDrawingIsRefused)
	{
		EXPECT_FALSE(AVPE::SvgArt::Rasterize("no drawing", 1.0f).has_value());
	}
} // namespace
