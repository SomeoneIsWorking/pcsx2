#include "AVPE/MissionIntro.h"
#include "AVPE/NativeCameraOrbit.h"

#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cmath>
#include <map>
#include <numbers>

namespace
{
	using AVPE::NativeCameraOrbit;

	class NativeCameraOrbitTest : public testing::Test
	{
	protected:
		static constexpr u32 Camera = 0x01600000;

		std::map<u32, u32> words;
		NativeCameraOrbit orbit;
		NativeCameraOrbit::Guest guest;

		void SetUp() override
		{
			guest.read.word = [this](const u32 address, u32* value) { *value = words[address]; return true; };
			guest.read.is_object = [](const u32 address) { return address == Camera; };
			guest.write = [this](const u32 address, const u32 value) { words[address] = value; return true; };
			words[NativeCameraOrbit::CameraInstance] = Camera;
			const std::array<float, 3> offset{0.0f, 21.395f, 26.743f};
			for (u32 axis = 0; axis < 3; axis++)
				words[Camera + NativeCameraOrbit::OffsetOffset + axis * 4] = std::bit_cast<u32>(offset[axis]);
		}

		float Offset(const u32 axis) { return std::bit_cast<float>(words[Camera + NativeCameraOrbit::OffsetOffset + axis * 4]); }
		float Distance() { return std::hypot(Offset(0), Offset(1), Offset(2)); }

		void Settle()
		{
			for (int frame = 0; frame < 60; frame++)
				orbit.Step(guest);
		}
	};

	TEST_F(NativeCameraOrbitTest, AStepGoesNearerAlongTheSameLine)
	{
		const float before = Distance();
		orbit.Wheel(1.0f);
		orbit.Step(guest);
		EXPECT_LT(Distance(), before);
		EXPECT_GT(Distance(), before * NativeCameraOrbit::PerStep);
		Settle();
		EXPECT_NEAR(Distance(), before * NativeCameraOrbit::PerStep, 0.01f);
		EXPECT_NEAR(Offset(1) / Offset(2), 21.395f / 26.743f, 0.001f);
	}

	TEST_F(NativeCameraOrbitTest, ItStopsAtBothEnds)
	{
		orbit.Wheel(50.0f);
		Settle();
		EXPECT_NEAR(Distance(), NativeCameraOrbit::Nearest, 0.01f);
		orbit.Wheel(-50.0f);
		Settle();
		EXPECT_NEAR(Distance(), NativeCameraOrbit::Farthest, 0.01f);
	}

	TEST_F(NativeCameraOrbitTest, ATurnKeepsTheDistanceAndTheTilt)
	{
		const float before = Distance();
		orbit.Turn(std::numbers::pi_v<float> / 2.0f, 0.0f);
		Settle();
		EXPECT_NEAR(Distance(), before, 0.01f);
		EXPECT_NEAR(Offset(0), -21.395f, 0.01f);
		EXPECT_NEAR(Offset(1), 0.0f, 0.01f);
		EXPECT_NEAR(Offset(2), 26.743f, 0.01f);
	}

	TEST_F(NativeCameraOrbitTest, TheTiltStopsAtBothEnds)
	{
		orbit.Turn(0.0f, 5.0f);
		Settle();
		EXPECT_NEAR(std::asin(Offset(2) / Distance()), NativeCameraOrbit::Highest, 0.001f);
		orbit.Turn(0.0f, -5.0f);
		Settle();
		EXPECT_NEAR(std::asin(Offset(2) / Distance()), NativeCameraOrbit::Lowest, 0.001f);
	}

	TEST_F(NativeCameraOrbitTest, StraightIsAMissionsFirstHeadingAtTheSameDistance)
	{
		orbit.Turn(4.0f, 0.1f);
		orbit.Wheel(2.0f);
		Settle();
		const float distance = Distance();
		// The short way: on from here, not back.
		const float x = Offset(0);
		orbit.Straighten();
		orbit.Step(guest);
		EXPECT_GT(Offset(0), x);
		Settle();
		EXPECT_NEAR(Offset(0), 0.0f, 0.01f);
		EXPECT_NEAR(Offset(1) / Offset(2), 21.395f / 26.743f, 0.001f);
		EXPECT_NEAR(Distance(), distance, 0.01f);
	}

	TEST_F(NativeCameraOrbitTest, TheIntroKeepsItsOwnCamera)
	{
		const float before = Distance();
		words[AVPE::MissionIntro::RunningAddress] = 1;
		orbit.Wheel(3.0f);
		Settle();
		words[AVPE::MissionIntro::RunningAddress] = 0;
		Settle();
		EXPECT_EQ(Distance(), before);
	}
} // namespace
