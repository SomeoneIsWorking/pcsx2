#include "AVPE/DepthLine.h"
#include "AVPE/WorldCamera.h"
#include "AVPE/WorldLight.h"

#include <gtest/gtest.h>

#include <limits>

namespace
{
	using AVPE::WorldCamera;
	using AVPE::WorldLight;
	using Stage = WorldLight::Stage;

	constexpr WorldLight::Draw Flat{};
	constexpr WorldLight::Draw Ground{.world = true, .writes_depth = true};
	constexpr WorldLight::Draw GroundMark{.world = true, .ground_mark = true};
	constexpr WorldLight::Draw Mist{.world = true};

	TEST(WorldLight, ShadeGoesOnTheSolidWorldOnceAndTheGlowUnderWhatIsFlat)
	{
		Stage stage = Stage::Flat;
		u32 shaded = 0;
		u32 finished = 0;
		const auto draw = [&](const WorldLight::Draw& next) {
			const WorldLight::Step step = WorldLight::Next(stage, next);
			shaded += step.shade;
			finished += step.finish;
			stage = step.next;
		};
		for (const WorldLight::Draw& next : {Flat, Ground, GroundMark, Ground})
			draw(next);
		EXPECT_EQ(shaded, 0u);
		draw(Mist);
		EXPECT_EQ(shaded, 1u);
		// A plant drawn after the first mist.
		draw(Ground);
		draw(Mist);
		EXPECT_EQ(finished, 0u);
		draw(Flat);
		draw(Flat);
		EXPECT_EQ(shaded, 1u);
		EXPECT_EQ(finished, 1u);
	}

	TEST(WorldLight, AWorldWithoutMistIsShadedToo)
	{
		const WorldLight::Step step = WorldLight::Next(Stage::Solid, Flat);
		EXPECT_TRUE(step.shade);
		EXPECT_TRUE(step.finish);
	}

	TEST(DepthLine, OneCornerThatIsOffDoesNotTurnIt)
	{
		AVPE::DepthLine line;
		line.See(0.002, 0.024);
		EXPECT_FALSE(line.Get().has_value());
		for (u32 i = 0; i <= 100; i++)
			line.See(0.002 + 0.0000003 * i, 0.024 + 0.0001 * i);
		line.See(0.00203, 0.0335);
		const AVPE::DepthLine::Line got = line.Get().value();
		EXPECT_NEAR((0.002f - got.offset) * got.factor, 0.024f, 0.0001f);
		EXPECT_NEAR((0.00203f - got.offset) * got.factor, 0.034f, 0.0001f);
	}

	TEST(WorldCamera, ComesFromTheMatrixToTheScreen)
	{
		// Looking down along -y, the world's -z up the screen, 0.5 and 0.7 to half a picture.
		const std::array<float, 16> matrix{2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, -1.0f, 0.0f, -1.5f, 0.0f, 0.0f, 3.0f, 4.0f, 5.0f, 6.0f};
		const WorldCamera camera = WorldCamera::FromMatrix(matrix).value();
		EXPECT_FLOAT_EQ(camera.across, 2.0f);
		EXPECT_FLOAT_EQ(camera.down, 1.5f);
		// Straight up comes towards the camera.
		EXPECT_EQ(camera.Seen({0.0f, 1.0f, 0.0f}), (WorldCamera::Direction{0.0f, 0.0f, -1.0f}));
		EXPECT_EQ(camera.Seen({0.0f, 0.0f, -1.0f}), (WorldCamera::Direction{0.0f, -1.0f, 0.0f}));
	}

	TEST(WorldCamera, AMatrixOfSomethingElseIsNone)
	{
		EXPECT_FALSE(WorldCamera::FromMatrix({}).has_value());
		std::array<float, 16> matrix{};
		matrix.fill(std::numeric_limits<float>::quiet_NaN());
		EXPECT_FALSE(WorldCamera::FromMatrix(matrix).has_value());
		matrix.fill(1.0f);
		EXPECT_FALSE(WorldCamera::FromMatrix(matrix).has_value());
	}
} // namespace
