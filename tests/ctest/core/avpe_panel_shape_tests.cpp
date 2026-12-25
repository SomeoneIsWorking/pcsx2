// The outlines of the game's flat panels. Fork-local.

#include "AVPE/PanelShape.h"
#include "AVPE/SvgArt.h"

#include <gtest/gtest.h>

#include <vector>

namespace
{
	using AVPE::PanelShape;
	using AVPE::SvgArt;

	// A frame from 0 to 40 with a hole from 10 to 30, as one strip around it.
	std::vector<PanelShape::Vertex> Ring()
	{
		const std::vector<PanelShape::Point> outer{{0, 0}, {40, 0}, {40, 40}, {0, 40}, {0, 0}};
		const std::vector<PanelShape::Point> inner{{10, 10}, {30, 10}, {30, 30}, {10, 30}, {10, 10}};
		std::vector<PanelShape::Vertex> strip;
		for (size_t corner = 0; corner < outer.size(); corner++)
		{
			strip.push_back({outer[corner], corner > 0});
			strip.push_back({inner[corner], corner > 0});
		}
		return strip;
	}

	u32 Alpha(const SvgArt::Pixels& pixels, const int x, const int y) { return pixels.data[static_cast<size_t>(y * pixels.width + x)] >> 24; }

	TEST(PanelShapeTest, AFrameHasTwoOutlines)
	{
		const PanelShape shape = PanelShape::Of(Ring());
		ASSERT_EQ(shape.loops.size(), 2u);
		EXPECT_EQ(shape.loops[0].size(), 4u);
		EXPECT_EQ(shape.loops[1].size(), 4u);
	}

	TEST(PanelShapeTest, WhatEndsNoTriangleIsNoPartOfIt)
	{
		std::vector<PanelShape::Vertex> strip{{{0, 0}, false}, {{10, 0}, false}, {{0, 10}, true}, {{90, 90}, false}, {{99, 90}, false}};
		const PanelShape shape = PanelShape::Of(strip);
		ASSERT_EQ(shape.loops.size(), 1u);
		EXPECT_EQ(shape.loops[0].size(), 3u);
	}

	TEST(PanelShapeTest, PanelsThatTouchAtACornerStayApart)
	{
		std::vector<PanelShape::Vertex> strips;
		for (const float at : {0.0f, 10.0f})
		{
			strips.push_back({{at, at}, false});
			strips.push_back({{at + 10.0f, at}, false});
			strips.push_back({{at, at + 10.0f}, true});
			strips.push_back({{at + 10.0f, at + 10.0f}, true});
		}
		const PanelShape shape = PanelShape::Of(strips);
		ASSERT_EQ(shape.loops.size(), 2u);
		EXPECT_EQ(shape.loops[0].size(), 4u);
		EXPECT_EQ(shape.loops[1].size(), 4u);
	}

	TEST(PanelShapeTest, ADrawingLeavesTheHoleOpen)
	{
		const PanelShape shape = PanelShape::Of(Ring());
		const PanelShape::Drawing drawing = shape.Draw(PanelShape::Part::Body, {2.0f, 3.0f});
		const auto pixels = SvgArt::Rasterize(drawing.svg, 1.0f);
		ASSERT_TRUE(pixels.has_value());
		const auto at = [&](const float x, const float y) { return Alpha(*pixels, static_cast<int>(x * 2.0f) - drawing.left, static_cast<int>(y * 3.0f) - drawing.top); };
		EXPECT_GT(at(5, 20), 200u);
		EXPECT_GT(at(20, 35), 200u);
		EXPECT_EQ(at(20, 20), 0u);
		EXPECT_EQ(Alpha(*pixels, 0, 0), 0u);
	}

	TEST(PanelShapeTest, ACornerOfAFewPartsIsDrawnRound)
	{
		// The middle of a corner's arc lies outside the straight line between its ends.
		const PanelShape coarse{.loops = {{{0, 10}, {2.93f, 2.93f}, {10, 0}, {60, 0}, {60, 40}, {0, 40}}}};
		const PanelShape::Drawing drawing = coarse.Draw(PanelShape::Part::Body, {8.0f, 8.0f});
		const auto pixels = SvgArt::Rasterize(drawing.svg, 1.0f);
		ASSERT_TRUE(pixels.has_value());
		// On the circle around (10, 10) at a quarter of the turn; the polygon ends 0.76 further in.
		const float x = 10.0f - 9.6f * 0.9239f;
		const float y = 10.0f - 9.6f * 0.3827f;
		EXPECT_GT(Alpha(*pixels, static_cast<int>(x * 8.0f) - drawing.left, static_cast<int>(y * 8.0f) - drawing.top), 200u);
	}

	TEST(PanelShapeTest, EveryPartOfABoxCanBeDrawn)
	{
		const PanelShape box = PanelShape::Box(120.0f, 34.0f, 5.0f, 3.0f, true);
		ASSERT_EQ(box.loops.size(), 2u);
		for (const auto part : {PanelShape::Part::Body, PanelShape::Part::Sheen, PanelShape::Part::ChosenSheen, PanelShape::Part::Rim, PanelShape::Part::ChosenRim})
			EXPECT_TRUE(SvgArt::Rasterize(box.Draw(part, {2.41f, 2.41f}).svg, 1.0f).has_value());
	}
} // namespace
