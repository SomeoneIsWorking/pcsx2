#include "AVPE/MissionIntro.h"
#include "AVPE/NativeCameraInput.h"
#include "AVPE/NativeCameraOrbit.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <map>
#include <numbers>
#include <utility>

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

	using AVPE::NativeCameraInput::HeldMove;

	// GAvPCamera's own way with a speed: it goes towards it, slower up than down, and forgets it.
	class NativeCameraMoveTest : public testing::Test
	{
	protected:
		static constexpr u32 Camera = 0x500000;
		static constexpr u32 SpeedX = Camera + 0x158;
		static constexpr float Speed = 30.0f;
		static constexpr float Faster = 60.0f;
		static constexpr float Slower = 120.0f;
		static inline std::map<u32, u32> s_words;
		static constexpr HeldMove::Guest Guest{
			.read = [](const u32 address, u32* const value) { *value = s_words[address]; return true; },
			.write = [](const u32 address, const u32 value) { s_words[address] = value; return true; },
		};

		void SetUp() override { s_words = {{NativeCameraOrbit::CameraInstance, Camera}}; }

		// How far the camera gets in this time, in seconds. `period` 0 is a move in every frame.
		static float Travel(const float seconds, const float frame, const float phase, const float period)
		{
			HeldMove move;
			float next = phase;
			float speed = 0.0f;
			float place = 0.0f;
			for (long count = 0; count < std::lround(seconds / frame); count++)
			{
				const float now = static_cast<float>(count) * frame;
				if (next <= now)
				{
					s_words[SpeedX] = std::bit_cast<u32>(Speed);
					move.Keep(Camera, Speed, 0.0f);
					// Those that came while the first one waited for its frame are one with it.
					while (next <= now)
						next += std::max(period, frame * 0.5f);
				}
				move.Step(Guest);
				const float wanted = std::bit_cast<float>(std::exchange(s_words[SpeedX], 0));
				speed = wanted > speed ? std::min(wanted, speed + Faster * frame) : std::max(wanted, speed - Slower * frame);
				place += speed * frame;
			}
			return place;
		}
	};

	TEST_F(NativeCameraMoveTest, ASecondGoesAsFarHoweverTheTimerFallsAgainstTheFrames)
	{
		constexpr float Second = 1.0f;
		// As far as with the pad on the console.
		const float expected = Travel(Second, 1.0f / 30.0f, 0.0f, 0.0f);
		for (const float frame : {1.0f / 60.0f, 1.0f / 59.94f, 1.0f / 30.0f, 1.0f / 20.0f})
		{
			for (const float period : {0.016f, 0.0167f, 0.025f, 0.034f, 0.05f, 0.07f, 0.1f, 0.15f})
			{
				for (int part = 0; part < 8; part++)
				{
					// What is left of the first move's own delay is not the matter here.
					const float phase = frame * static_cast<float>(part) / 8.0f;
					const float place = Travel(Second + (part == 0 ? 0.0f : frame), frame, phase, period);
					EXPECT_NEAR(place, expected, expected * 0.06f) << "frame " << frame << " period " << period << " phase " << phase;
				}
			}
		}
	}

	TEST_F(NativeCameraMoveTest, LettingGoEndsItAtOnceAndSilenceInTime)
	{
		HeldMove move;
		const auto frames_moved = [&move] {
			u32 frames = 0;
			for (u32 frame = 0; frame < 40; frame++)
			{
				move.Step(Guest);
				frames += std::exchange(s_words[SpeedX], 0) != 0 ? 1 : 0;
			}
			return frames;
		};
		move.Keep(Camera, Speed, 0.0f);
		EXPECT_EQ(frames_moved(), HeldMove::LongestWait);
		move.Keep(Camera, Speed, 0.0f);
		move.LetGo();
		EXPECT_EQ(frames_moved(), 0u);
		// A new move after it counts again.
		move.LetGo();
		move.Keep(Camera, Speed, 0.0f);
		EXPECT_EQ(frames_moved(), HeldMove::LongestWait);
		// Another mission's camera is left alone.
		move.Keep(Camera, Speed, 0.0f);
		s_words[NativeCameraOrbit::CameraInstance] = Camera + 0x1000;
		EXPECT_EQ(frames_moved(), 0u);
	}
} // namespace
