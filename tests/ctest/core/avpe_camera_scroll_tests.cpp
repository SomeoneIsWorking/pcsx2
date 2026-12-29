#include "AVPE/CameraScroll.h"

#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cmath>
#include <map>

namespace
{
	using AVPE::CameraScroll;
	using Source = CameraScroll::Source;

	class CameraScrollTest : public testing::Test
	{
	protected:
		static constexpr u32 Camera = 0x01600000;
		static constexpr float Frame = 1.0f / 60.0f;

		std::map<u32, u32> words;
		CameraScroll scroll;
		CameraScroll::Guest guest;

		void SetUp() override
		{
			guest.read.word = [this](const u32 address, u32* value) { *value = words[address]; return true; };
			guest.read.is_object = [](const u32 address) { return address == Camera; };
			guest.write = [this](const u32 address, const u32 value) { words[address] = value; return true; };
			words[CameraScroll::CameraInstance] = Camera;
			Stand(1.0f);
		}

		// As a mission begins, and nearer or farther.
		void Stand(const float times)
		{
			const std::array<float, 3> offset{0.0f, 21.395f * times, 26.743f * times};
			for (u32 axis = 0; axis < 3; axis++)
				words[Camera + CameraScroll::OffsetOffset + axis * 4] = std::bit_cast<u32>(offset[axis]);
		}

		float Speed(const u32 axis) { return std::bit_cast<float>(words[Camera + CameraScroll::SpeedOffset + axis * 4]); }

		void Run(const float seconds, const float frame = Frame)
		{
			for (long count = std::lround(seconds / frame); count > 0; count--)
				scroll.Step(guest, frame);
		}
	};

	TEST_F(CameraScrollTest, ItGoesTheWayTheScreenShows)
	{
		// As a mission begins, the game's own numbers grow to the screen's right and down.
		scroll.Go(Source::Keys, 1.0f, 0.0f);
		Run(1.0f);
		EXPECT_GT(Speed(0), 0.0f);
		EXPECT_NEAR(Speed(1), 0.0f, 0.001f);
		scroll.Go(Source::Keys, 0.0f, 1.0f);
		Run(1.0f);
		EXPECT_NEAR(Speed(0), 0.0f, 0.001f);
		EXPECT_GT(Speed(1), 0.0f);
	}

	TEST_F(CameraScrollTest, ItIsQuickToStartAndToStopWhateverTheFrameRate)
	{
		for (const float frame : {1.0f / 60.0f, 1.0f / 30.0f})
		{
			scroll.Go(Source::Edge, 0.0f, 1.0f);
			scroll.Step(guest, frame);
			const float full = 34.247f * CameraScroll::NormalSpeed;
			EXPECT_GT(Speed(1), full * 0.25f);
			Run(0.2f, frame);
			EXPECT_NEAR(Speed(1), full, full * 0.02f);
			scroll.Go(Source::Edge, 0.0f, 0.0f);
			Run(0.1f, frame);
			EXPECT_LT(Speed(1), full * 0.15f);
			Run(0.2f, frame);
			EXPECT_EQ(Speed(1), 0.0f);
		}
	}

	TEST_F(CameraScrollTest, ADiagonalAndBothSourcesAreNoFaster)
	{
		scroll.Go(Source::Keys, 1.0f, 0.0f);
		Run(1.0f);
		const float straight = std::hypot(Speed(0), Speed(1));
		scroll.Go(Source::Keys, 1.0f, 1.0f);
		Run(1.0f);
		EXPECT_NEAR(std::hypot(Speed(0), Speed(1)), straight, 0.01f);
		scroll.Go(Source::Edge, 1.0f, 1.0f);
		Run(1.0f);
		EXPECT_NEAR(std::hypot(Speed(0), Speed(1)), straight, 0.01f);
		scroll.Go(Source::Keys, -1.0f, -1.0f);
		Run(1.0f);
		EXPECT_FALSE(scroll.Goes());
		EXPECT_EQ(Speed(1), 0.0f);
	}

	TEST_F(CameraScrollTest, FromFartherAwayItGoesFartherAndThePaceCounts)
	{
		scroll.Go(Source::Keys, 0.0f, 1.0f);
		Run(1.0f);
		const float near = Speed(1);
		Stand(1.5f);
		Run(1.0f);
		EXPECT_NEAR(Speed(1), near * 1.5f, 0.01f);
		scroll.SetPace(2.0f);
		Run(1.0f);
		EXPECT_NEAR(Speed(1), near * 3.0f, 0.01f);
	}

	TEST_F(CameraScrollTest, StandingStillItLeavesTheGamesCameraAlone)
	{
		words[Camera + CameraScroll::FollowedOffset] = 0x01234560;
		words[Camera + CameraScroll::SpeedOffset] = 5;
		Run(0.5f);
		EXPECT_EQ(words[Camera + CameraScroll::FollowedOffset], 0x01234560u);
		EXPECT_EQ(words[Camera + CameraScroll::SpeedOffset], 5u);
		scroll.Go(Source::Keys, 1.0f, 0.0f);
		scroll.Step(guest, Frame);
		EXPECT_EQ(words[Camera + CameraScroll::FollowedOffset], 0u);
	}
} // namespace
