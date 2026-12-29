#include "AVPE/GameCursor.h"

#include "imgui.h"
#include "imgui_internal.h"

#include <gtest/gtest.h>

namespace
{
	using AVPE::GameCursor;

	class GameCursorTest : public testing::Test
	{
	protected:
		ImDrawListSharedData shared;
		ImDrawList draw{&shared};

		void SetUp() override
		{
			draw._ResetForNewFrame();
			draw.Flags = ImDrawListFlags_None;
		}

		static u32 At(const GameCursor::Picture& picture, const int x, const int y)
		{
			return picture.pixels[static_cast<size_t>(y + picture.hot_y) * picture.width + x + picture.hot_x];
		}
	};

	TEST_F(GameCursorTest, ThePictureHasTheWholeDrawingAndPointsAtItsOrigin)
	{
		draw.AddTriangleFilled({-3.0f, -2.0f}, {5.0f, -2.0f}, {-3.0f, 6.0f}, IM_COL32(200, 100, 50, 255));
		const GameCursor::Picture picture = GameCursor::Rasterize(draw);
		EXPECT_EQ(picture.width, 8);
		EXPECT_EQ(picture.height, 8);
		EXPECT_EQ(picture.hot_x, 3);
		EXPECT_EQ(picture.hot_y, 2);
		EXPECT_EQ(At(picture, 0, 0), 0xFF3264C8u);
		EXPECT_EQ(At(picture, 4, 5), 0u);
	}

	TEST_F(GameCursorTest, TwoTrianglesMeetWithoutASeamAndTheNextLiesOverThem)
	{
		draw.PrimReserve(6, 4);
		draw.PrimRect({0.0f, 0.0f}, {4.0f, 4.0f}, IM_COL32(255, 255, 255, 128));
		GameCursor::Picture picture = GameCursor::Rasterize(draw);
		for (const u32 pixel : picture.pixels)
			EXPECT_EQ(pixel, 0x80808080u);
		draw.PrimReserve(6, 4);
		draw.PrimRect({0.0f, 0.0f}, {4.0f, 4.0f}, IM_COL32(0, 0, 0, 255));
		picture = GameCursor::Rasterize(draw);
		EXPECT_EQ(At(picture, 1, 1), 0xFF000000u);
	}

	TEST_F(GameCursorTest, NothingDrawnIsNoPicture)
	{
		EXPECT_TRUE(GameCursor::Rasterize(draw).pixels.empty());
	}
} // namespace
