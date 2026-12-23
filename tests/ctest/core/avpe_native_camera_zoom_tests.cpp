#include "AVPE/MissionIntro.h"
#include "AVPE/NativeCameraZoom.h"

#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cmath>
#include <map>

namespace
{
	using AVPE::NativeCameraZoom;

	class NativeCameraZoomTest : public testing::Test
	{
	protected:
		static constexpr u32 Camera = 0x01600000;

		std::map<u32, u32> words;
		NativeCameraZoom zoom;
		NativeCameraZoom::Guest guest;

		void SetUp() override
		{
			guest.read.word = [this](const u32 address, u32* value) { *value = words[address]; return true; };
			guest.read.is_object = [](const u32 address) { return address == Camera; };
			guest.write = [this](const u32 address, const u32 value) { words[address] = value; return true; };
			words[NativeCameraZoom::CameraInstance] = Camera;
			const std::array<float, 3> offset{0.0f, 21.4f, 26.7f};
			for (u32 axis = 0; axis < 3; axis++)
				words[Camera + NativeCameraZoom::OffsetOffset + axis * 4] = std::bit_cast<u32>(offset[axis]);
		}

		float Offset(const u32 axis) { return std::bit_cast<float>(words[Camera + NativeCameraZoom::OffsetOffset + axis * 4]); }
		float Distance() { return std::hypot(Offset(0), Offset(1), Offset(2)); }

		void Settle()
		{
			for (int frame = 0; frame < 60; frame++)
				zoom.Step(guest);
		}
	};

	TEST_F(NativeCameraZoomTest, AStepGoesNearerAlongTheSameLine)
	{
		const float before = Distance();
		zoom.Wheel(1.0f);
		zoom.Step(guest);
		EXPECT_LT(Distance(), before);
		EXPECT_GT(Distance(), before * NativeCameraZoom::PerStep);
		Settle();
		EXPECT_NEAR(Distance(), before * NativeCameraZoom::PerStep, 0.01f);
		EXPECT_NEAR(Offset(1) / Offset(2), 21.4f / 26.7f, 0.001f);
	}

	TEST_F(NativeCameraZoomTest, ItStopsAtBothEnds)
	{
		zoom.Wheel(50.0f);
		Settle();
		EXPECT_NEAR(Distance(), NativeCameraZoom::Nearest, 0.01f);
		zoom.Wheel(-50.0f);
		Settle();
		EXPECT_NEAR(Distance(), NativeCameraZoom::Farthest, 0.01f);
	}

	TEST_F(NativeCameraZoomTest, TheIntroKeepsItsOwnCamera)
	{
		const float before = Distance();
		words[AVPE::MissionIntro::RunningAddress] = 1;
		zoom.Wheel(3.0f);
		Settle();
		words[AVPE::MissionIntro::RunningAddress] = 0;
		Settle();
		EXPECT_EQ(Distance(), before);
	}
} // namespace
