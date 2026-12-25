#include "AVPE/DecorFog.h"
#include "GS/GSState.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>

namespace
{
	using AVPE::DecorFog;

	// Four corners of ground from (10, 20) on: seen now, seen before, never seen, seen now.
	DecorFog::Fog SmallFog()
	{
		return {.light = {255, 1, 0, 255}, .across = 2, .down = 2, .left = 10.0f, .top = 20.0f, .seen_now = {1.0f, 1.0f, 1.0f}, .never_seen = {}, .seen_before = {0.5f, 0.5f, 0.5f}};
	}

	// As the game writes it: a camera 30 above the place (10.5, 20.5), looking straight down.
	std::array<float, 24> SlotFromAbove()
	{
		constexpr float Near = 2.0f;
		constexpr float Far = 75.0f;
		constexpr float Depth = Far / (Far - Near);
		// Rows: what x, y, z and 1 add to the clip space's x, y, z and w. Away from the camera is -z.
		return {3.0f, 0.0f, 0.0f, 0.0f,
			0.0f, 5.0f, 0.0f, 0.0f,
			0.0f, 0.0f, -Depth, -1.0f,
			-31.5f, -102.5f, Depth * 30.0f - Depth * Near, 30.0f,
			320.0f, 224.0f, -8000000.0f, 0.0f,
			2048.0f, 2040.0f, 8000001.0f, 0.0f};
	}

	GSVertex Corner(const DecorFog::Point& world, const u8 opacity)
	{
		const std::array<float, 24> slot = SlotFromAbove();
		std::array<float, 4> clip{};
		for (size_t part = 0; part < 4; part++)
			clip[part] = world[0] * slot[part] + world[1] * slot[4 + part] + world[2] * slot[8 + part] + slot[12 + part];
		GSVertex corner{};
		corner.XYZ.X = static_cast<u16>(std::lround((clip[0] / clip[3] * slot[16] + slot[20]) * 16.0f));
		corner.XYZ.Y = static_cast<u16>(std::lround((clip[1] / clip[3] * slot[17] + slot[21]) * 16.0f));
		corner.XYZ.Z = static_cast<u32>(clip[2] / clip[3] * slot[18] + slot[22]);
		corner.RGBAQ.R = 100;
		corner.RGBAQ.G = 100;
		corner.RGBAQ.B = 100;
		corner.RGBAQ.A = opacity;
		return corner;
	}

	TEST(DecorFog, AnUnseenPlaceIsDarkAndLightFadesOverItsLastTwoSeconds)
	{
		EXPECT_EQ(DecorFog::Fog::LightOf(-1.0f, 50.0f), 0);
		// What the game writes for ground at the edge of sight.
		EXPECT_EQ(DecorFog::Fog::LightOf(0.0001f, 50.0f), 1);
		EXPECT_EQ(DecorFog::Fog::LightOf(53.5f, 50.0f), 255);
		EXPECT_NEAR(DecorFog::Fog::LightOf(51.0f, 50.0f), 132, 2);
	}

	TEST(DecorFog, LightGoesEvenlyFromCornerToCorner)
	{
		const DecorFog::Fog fog = SmallFog();
		EXPECT_FLOAT_EQ(fog.At(10.0f, 20.0f)[0], 1.0f);
		EXPECT_FLOAT_EQ(fog.At(11.0f, 20.0f)[0], 0.5f);
		EXPECT_FLOAT_EQ(fog.At(10.0f, 21.0f)[0], 0.0f);
		EXPECT_FLOAT_EQ(fog.At(10.5f, 20.0f)[0], 0.75f);
		EXPECT_FLOAT_EQ(fog.At(10.0f, 20.25f)[0], 0.75f);
		// Off the map as at its edge.
		EXPECT_FLOAT_EQ(fog.At(0.0f, 0.0f)[0], 1.0f);
	}

	TEST(DecorFog, CornersGetTheLightOfTheGroundBelowThemAndKeepTheirOpacity)
	{
		const std::optional<DecorFog::View> view = DecorFog::View::From(SlotFromAbove());
		ASSERT_TRUE(view.has_value());
		// Lit, and high above unseen ground.
		std::array corners{Corner({10.0f, 20.0f, 0.0f}, 121), Corner({10.0f, 21.0f, 3.0f}, 127)};
		const DecorFog::Point world = view->World(corners[1].XYZ.X / 16.0f, corners[1].XYZ.Y / 16.0f, static_cast<float>(corners[1].XYZ.Z));
		EXPECT_NEAR(world[0], 10.0f, 0.02f);
		EXPECT_NEAR(world[1], 21.0f, 0.02f);
		EXPECT_NEAR(world[2], 3.0f, 0.02f);
		DecorFog::Shade(corners, {.fog = SmallFog(), .view = *view});
		EXPECT_NEAR(corners[0].RGBAQ.R, 100, 2);
		EXPECT_EQ(corners[0].RGBAQ.A, 121);
		EXPECT_NEAR(corners[1].RGBAQ.R, 0, 2);
		EXPECT_EQ(corners[1].RGBAQ.A, 127);
	}

	TEST(DecorFog, APlaceThatIsNoNumberIsOnTheMap)
	{
		EXPECT_FLOAT_EQ(SmallFog().At(NAN, NAN)[0], 1.0f);
	}

	TEST(DecorFog, TheMarkIsNoPartOfTheBlendAndNoMarkedDrawIsJoinedWithAnother)
	{
		// What the game sets, and what it is with the mark.
		for (const u32 blend : {0x00u, 0x44u, 0x48u, 0x06u})
			EXPECT_FALSE(DecorFog::IsMarked(blend));
		for (const u32 blend : {0x00u, 0x44u, 0x48u})
		{
			GIFRegALPHA given{};
			given.U32[0] = blend;
			GIFRegALPHA marked{};
			marked.U32[0] = blend | DecorFog::BlendMark;
			EXPECT_TRUE(DecorFog::IsMarked(marked.U32[0]));
			EXPECT_TRUE(marked.A == given.A && marked.B == given.B && marked.C == given.C && marked.D == given.D && marked.FIX == given.FIX);
		}
		EXPECT_NE(ALPHA_REG_MASK & DecorFog::BlendMark, 0u);
	}

	TEST(DecorFog, NoViewFromAnEmptySlot)
	{
		EXPECT_FALSE(DecorFog::View::From({}).has_value());
	}
} // namespace
