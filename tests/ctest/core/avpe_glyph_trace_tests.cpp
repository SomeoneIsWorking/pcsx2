// The game's letters at the window's resolution. Fork-local.

#include "AVPE/GlyphTrace.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <vector>

namespace
{
	using AVPE::GlyphTrace;

	constexpr int Size = 12;

	u32 Alpha(const u32 texel) { return texel >> 24; }

	// An upright stroke four texels wide with one soft texel at each side, as the game's letters have.
	std::vector<u32> Stroke(const u32 ink)
	{
		std::vector<u32> texels(Size * Size);
		for (int y = 2; y < 10; y++)
		{
			for (int x = 4; x < 8; x++)
				texels[static_cast<size_t>(y * Size + x)] = ink | (128u << 24);
			for (const int x : {3, 8})
				texels[static_cast<size_t>(y * Size + x)] = ink | (64u << 24);
		}
		return texels;
	}

	// Pixels of a row that are neither ink nor nothing.
	int SoftPixels(const GlyphTrace::Picture& picture, const int y)
	{
		int soft = 0;
		for (int x = 0; x < picture.width; x++)
		{
			const u32 alpha = Alpha(picture.data[static_cast<size_t>(y * picture.width + x)]);
			soft += alpha > 8 && alpha < 247;
		}
		return soft;
	}

	TEST(GlyphTraceTest, AnEnlargedLetterHasSharpEdges)
	{
		const GlyphTrace::Picture picture = GlyphTrace::Draw(Stroke(0xFFFFFF), Size, Size, 4.0f, 4.0f, 0.0f);
		ASSERT_EQ(picture.height, Size * 4 + 2 * GlyphTrace::Margin);
		const int middle = picture.height / 2;
		EXPECT_EQ(picture.data[static_cast<size_t>(middle * picture.width + picture.width / 2)], 0xFFFFFFFFu);
		EXPECT_EQ(Alpha(picture.data[static_cast<size_t>(middle * picture.width + 4)]), 0u);
		// Enlarged with nothing more, each soft texel alone would be four pixels wide.
		EXPECT_LE(SoftPixels(picture, middle), 4);
	}

	TEST(GlyphTraceTest, ThePhaseMovesALetterWithinAPixel)
	{
		const GlyphTrace::Picture at = GlyphTrace::Draw(Stroke(0xFFFFFF), Size, Size, 2.0f, 2.0f, 0.0f);
		const GlyphTrace::Picture moved = GlyphTrace::Draw(Stroke(0xFFFFFF), Size, Size, 2.0f, 2.0f, 0.5f);
		ASSERT_EQ(at.width, moved.width);
		const auto centre = [](const GlyphTrace::Picture& picture) {
			double weight = 0.0;
			double sum = 0.0;
			for (int x = 0; x < picture.width; x++)
			{
				const double alpha = Alpha(picture.data[static_cast<size_t>(picture.height / 2 * picture.width + x)]);
				weight += alpha;
				sum += alpha * x;
			}
			return sum / weight;
		};
		EXPECT_NEAR(centre(moved) - centre(at), 0.5, 0.05);
	}

	TEST(GlyphTraceTest, AColouredSignKeepsItsColours)
	{
		std::vector<u32> texels = Stroke(0x0000FF);
		for (int y = 2; y < 6; y++)
		{
			for (int x = 4; x < 8; x++)
				texels[static_cast<size_t>(y * Size + x)] = 0x00FF00u | (128u << 24);
		}
		EXPECT_FALSE(GlyphTrace::HasOneInk(texels));
		const GlyphTrace::Picture picture = GlyphTrace::Draw(texels, Size, Size, 4.0f, 4.0f, 0.0f);
		const auto pixel = [&](const int y) { return picture.data[static_cast<size_t>((y * 4 + 2 + GlyphTrace::Margin) * picture.width + 6 * 4 + GlyphTrace::Margin)]; };
		EXPECT_GT((pixel(3) >> 8) & 0xFF, 240u);
		EXPECT_LT(pixel(3) & 0xFF, 15u);
		EXPECT_GT(pixel(8) & 0xFF, 240u);
	}

	TEST(GlyphTraceTest, AShadedSignIsNoLetter)
	{
		EXPECT_TRUE(GlyphTrace::HasOneInk(Stroke(0xFFFFFF)));
		std::vector<u32> texels(Size * Size);
		for (int y = 0; y < Size; y++)
		{
			for (int x = 0; x < Size; x++)
			{
				const u32 light = static_cast<u32>(255 - 20 * y);
				texels[static_cast<size_t>(y * Size + x)] = light | (light << 8) | (light << 16) | (128u << 24);
			}
		}
		EXPECT_FALSE(GlyphTrace::HasOneInk(texels));
	}

	TEST(GlyphTraceTest, AnEmptyLetterIsNothing)
	{
		const std::vector<u32> texels(Size * Size);
		const GlyphTrace::Picture picture = GlyphTrace::Draw(texels, Size, Size, 1.5f, 1.6f, 0.25f);
		EXPECT_TRUE(std::ranges::all_of(picture.data, [](const u32 pixel) { return pixel == 0; }));
	}
} // namespace
