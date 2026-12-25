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
		// Looking straight down, the world's -y up the screen, 0.5 and 0.7 to half a picture.
		const std::array<float, 16> matrix{2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.5f, 0.0f, 0.0f, 0.0f, 0.0f, -1.0f, -1.0f, 3.0f, 4.0f, 5.0f, 6.0f};
		const WorldCamera camera = WorldCamera::FromMatrix(matrix).value();
		EXPECT_FLOAT_EQ(camera.zoom_across, 2.0f);
		EXPECT_FLOAT_EQ(camera.zoom_down, 1.5f);
		// Straight up comes towards the camera.
		EXPECT_EQ(camera.Seen(WorldLight::Up), (WorldCamera::Direction{0.0f, 0.0f, -1.0f}));
		EXPECT_EQ(camera.Seen({0.0f, -1.0f, 0.0f}), (WorldCamera::Direction{0.0f, -1.0f, 0.0f}));
	}

	TEST(WorldCamera, UpAndTheLightStayWhereTheyAreInTheWorldWhenItTurns)
	{
		// Marine 4 as it begins, and turned by 14, 61 and 115 degrees with the middle button.
		static constexpr std::array<std::array<float, 16>, 4> Matrices{{
			{2.92955f, 0.0f, 0.0f, 0.0f, 0.0f, 4.06680f, -0.65894f, -0.62471f, 0.0f, -3.25353f, -0.82365f, -0.78086f, -125.962f, -246.640f, 59.791f, 60.581f},
			{2.83951f, -1.00056f, 0.16212f, 0.15370f, 0.72076f, 3.94179f, -0.63868f, -0.60550f, 0.0f, -3.25353f, -0.82365f, -0.78086f, -162.449f, -196.617f, 51.686f, 52.897f},
			{1.42446f, -3.55368f, 0.57580f, 0.54588f, 2.55992f, 1.97743f, -0.32040f, -0.30376f, 0.0f, -3.25353f, -0.82365f, -0.78086f, -204.589f, 23.154f, 16.077f, 19.138f},
			{-1.23247f, -3.68939f, 0.59779f, 0.56673f, 2.65769f, -1.71091f, 0.27722f, 0.26282f, 0.0f, -3.25353f, -0.82365f, -0.78086f, -95.827f, 235.515f, -18.332f, -13.483f},
		}};
		for (const std::array<float, 16>& matrix : Matrices)
		{
			const WorldCamera camera = WorldCamera::FromMatrix(matrix).value();
			// The game never rolls its camera, and looks 51 degrees down.
			const WorldCamera::Direction up = camera.Seen(WorldLight::Up);
			EXPECT_NEAR(up[0], 0.0f, 0.001f);
			EXPECT_NEAR(up[1], -0.625f, 0.001f);
			EXPECT_NEAR(up[2], -0.781f, 0.001f);
			// Back in the world, by what the camera sees of the ground's own directions.
			const WorldCamera::Direction light = camera.Seen(WorldLight::Light);
			for (u32 axis = 0; axis < 3; axis++)
			{
				// Where a thing one step along is drawn, against the place before: right, down and away.
				const WorldCamera::Direction seen{matrix[axis * 4] / camera.zoom_across, matrix[axis * 4 + 1] / camera.zoom_down, matrix[axis * 4 + 3]};
				EXPECT_NEAR(light[0] * seen[0] + light[1] * seen[1] + light[2] * seen[2], WorldLight::Light[axis], 0.002f);
			}
		}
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
