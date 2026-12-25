#include "AVPE/DrawnPlaces.h"
#include "AVPE/FramePace.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstring>

namespace
{
	using AVPE::DrawnPlaces;
	using AVPE::FramePace;

	int TurnsInASecond(FramePace& pace, const int frames)
	{
		int turns = 0;
		for (int frame = 0; frame < frames; frame++)
		{
			const float seconds = 1.0f / static_cast<float>(frames);
			pace.BeginFrame({seconds, seconds}, seconds, {});
			turns += pace.IsTurn() ? 1 : 0;
		}
		return turns;
	}

	TEST(FramePace, TheGameWaitsForItsOwnTimeAtThirtyOnly)
	{
		FramePace pace;
		EXPECT_EQ(pace.TimeToReach(0.032f), 0.032f);
		pace.RunAtSixty(true);
		EXPECT_EQ(pace.TimeToReach(0.032f), 0.0f);
	}

	TEST(FramePace, TheRulesKeepThirtyTurnsASecond)
	{
		FramePace pace;
		EXPECT_EQ(TurnsInASecond(pace, 30), 30);
		EXPECT_EQ(TurnsInASecond(pace, 20), 20);
		pace.RunAtSixty(true);
		EXPECT_EQ(TurnsInASecond(pace, 60), 30);
		// A frame too slow for 60.
		EXPECT_EQ(TurnsInASecond(pace, 30), 30);
		EXPECT_EQ(TurnsInASecond(pace, 20), 20);
	}

	TEST(FramePace, TheClockShowsTheRulesTheirWholeTurn)
	{
		FramePace pace;
		pace.RunAtSixty(true);
		pace.BeginFrame({0.016f, 0.017f}, 0.017, {});
		EXPECT_FALSE(pace.IsTurn());
		EXPECT_NEAR(pace.PartOfTurn(), 0.51f, 0.001f);
		pace.BeginFrame({0.016f, 0.017f}, 0.017, {});
		ASSERT_TRUE(pace.IsTurn());
		EXPECT_EQ(pace.PartOfTurn(), 0.0f);
		EXPECT_FLOAT_EQ(pace.ClockFor(false).play, 0.032f);
		EXPECT_FLOAT_EQ(pace.ClockFor(false).pause, 0.034f);
		EXPECT_FLOAT_EQ(pace.ClockFor(true).play, 0.016f);
		pace.BeginFrame({0.016f, 0.017f}, 0.017, {});
		EXPECT_FALSE(pace.IsTurn());
	}

	TEST(FramePace, OnlyWhatIsSeenHasItsTurnInEveryFrame)
	{
		EXPECT_TRUE(FramePace::IsSmooth(AVPE::Symbol::Process__10GAvPCameraFv));
		EXPECT_TRUE(FramePace::IsSmooth(AVPE::Symbol::Process__9CRendererFv));
		EXPECT_FALSE(FramePace::IsSmooth(AVPE::Symbol::Process__5GUnitFv));
		EXPECT_FALSE(FramePace::IsSmooth(AVPE::Symbol::Process__9GAIPlayerFv));
	}

	// Seconds of the game, each frame taking the PC this long.
	void PlaySeconds(FramePace& pace, const int seconds, const double host, const int frames = 60, const FramePace::Card& card = {})
	{
		const float game = 1.0f / static_cast<float>(frames);
		for (int frame = 0; frame < seconds * frames; frame++)
			pace.BeginFrame({game, game}, host, card);
	}

	TEST(FramePace, OnAPcTooSlowForSixtyTheGameDrawsOneFrameForATurn)
	{
		FramePace pace;
		pace.RunAtSixty(true);
		PlaySeconds(pace, 5, 1.0 / 60.0);
		EXPECT_EQ(pace.TimeToReach(0.032f), 0.0f);
		PlaySeconds(pace, 1, 1.0 / 45.0);
		EXPECT_EQ(pace.TimeToReach(0.032f), 0.032f);
		EXPECT_TRUE(pace.IsSixty());
		// Slower still, as slow as the game itself ever lets it be.
		PlaySeconds(pace, 1, 1.0 / 45.0);
		EXPECT_EQ(pace.TimeToReach(0.032f), 0.049f);
		PlaySeconds(pace, 5, 1.0 / 45.0);
		EXPECT_EQ(pace.TimeToReach(0.032f), 0.065f);
		// It tries again, one step after the other.
		PlaySeconds(pace, 21, 1.0 / 60.0);
		EXPECT_EQ(pace.TimeToReach(0.032f), 0.049f);
		PlaySeconds(pace, 402, 1.0 / 60.0);
		EXPECT_EQ(pace.TimeToReach(0.032f), 0.0f);
	}

	TEST(FramePace, AtThirtyASlowPcTakesMoreFieldsToo)
	{
		FramePace pace;
		PlaySeconds(pace, 1, 1.0 / 25.0, 30);
		EXPECT_EQ(pace.TimeToReach(0.032f), 0.049f);
		PlaySeconds(pace, 22, 1.0 / 30.0, 30);
		EXPECT_EQ(pace.TimeToReach(0.032f), 0.032f);
	}

	TEST(FramePace, ARunThatRepeatsItselfIgnoresASlowPc)
	{
		FramePace pace;
		pace.IgnoreHost();
		PlaySeconds(pace, 5, 1.0 / 5.0, 30);
		EXPECT_EQ(pace.TimeToReach(0.032f), 0.032f);
	}

	TEST(FramePace, LooksGoBeforeFramesWhereTheGraphicsCardIsSlow)
	{
		FramePace pace;
		pace.RunAtSixty(true);
		PlaySeconds(pace, 1, 1.0 / 45.0, 60, {.load = 0.99f, .looks = 2});
		EXPECT_EQ(pace.LooksLeftOut(), 1);
		EXPECT_EQ(pace.TimeToReach(0.032f), 0.0f);
		PlaySeconds(pace, 1, 1.0 / 50.0, 60, {.load = 0.99f, .looks = 2});
		PlaySeconds(pace, 1, 1.0 / 50.0, 60, {.load = 0.99f, .looks = 2});
		EXPECT_EQ(pace.LooksLeftOut(), 2);
		EXPECT_EQ(pace.TimeToReach(0.032f), 0.032f);
		// Frames come back first, and a look only to a card with time for it.
		PlaySeconds(pace, 21, 1.0 / 60.0, 60, {.load = 0.7f, .looks = 2});
		EXPECT_EQ(pace.TimeToReach(0.032f), 0.0f);
		PlaySeconds(pace, 90, 1.0 / 60.0, 60, {.load = 0.7f, .looks = 2});
		EXPECT_EQ(pace.LooksLeftOut(), 2);
		PlaySeconds(pace, 1, 1.0 / 60.0, 60, {.load = 0.5f, .looks = 2});
		EXPECT_EQ(pace.LooksLeftOut(), 1);
		// The player turned them off.
		PlaySeconds(pace, 1, 1.0 / 60.0);
		EXPECT_EQ(pace.LooksLeftOut(), 0);
	}

	TEST(FramePace, LooksStayWhereTheProcessorIsSlow)
	{
		FramePace pace;
		pace.RunAtSixty(true);
		PlaySeconds(pace, 1, 1.0 / 45.0, 60, {.load = 0.5f, .looks = 2});
		EXPECT_EQ(pace.LooksLeftOut(), 0);
		EXPECT_EQ(pace.TimeToReach(0.032f), 0.032f);
		EXPECT_TRUE(pace.IsLate());
	}

	TEST(FramePace, AStallIsNoSlowPc)
	{
		FramePace pace;
		pace.RunAtSixty(true);
		for (int second = 0; second < 5; second++)
		{
			PlaySeconds(pace, 1, 1.0 / 60.0);
			pace.BeginFrame({1.0f / 60.0f, 1.0f / 60.0f}, 0.4, {});
		}
		EXPECT_EQ(pace.TimeToReach(0.032f), 0.0f);
	}

	class DrawnPlacesTest : public testing::Test
	{
	protected:
		static constexpr u32 Object = 0x1000;
		static constexpr u32 Handle = 0x10002;

		DrawnPlacesTest() { std::memcpy(&m_memory[Object + DrawnPlaces::HandleOffset], &Handle, sizeof(Handle)); }

		float& X() { return reinterpret_cast<float&>(m_memory[Object + DrawnPlaces::PlaceOffset]); }
		float& Yaw() { return reinterpret_cast<float&>(m_memory[Object + DrawnPlaces::PlaceOffset + 4 * sizeof(float)]); }

		// A turn of the rules.
		void Go(const float x, const float yaw)
		{
			m_places.BeginTurn(m_guest);
			m_places.Move(m_guest, Object);
			X() = x;
			Yaw() = yaw;
		}

		std::array<u8, 0x2000> m_memory{};
		u32 m_living = Object;
		DrawnPlaces m_places;
		const DrawnPlaces::Guest m_guest{
			.read = [this](const u32 address, void* const to, const u32 size) { std::memcpy(to, &m_memory[address], size); return true; },
			.write = [this](const u32 address, const void* const from, const u32 size) { std::memcpy(&m_memory[address], from, size); return true; },
			.object = [this](const u32 handle) { return handle == Handle ? m_living : 0; },
		};
	};

	TEST_F(DrawnPlacesTest, AnObjectIsDrawnOnItsWayAndTheRulesKeepItsPlace)
	{
		X() = 10.0f;
		Go(12.0f, 0.0f);
		m_places.Draw(m_guest, 0.0f);
		EXPECT_FLOAT_EQ(X(), 10.0f);
		m_places.Draw(m_guest, 0.5f);
		EXPECT_FLOAT_EQ(X(), 11.0f);
		m_places.BeginTurn(m_guest);
		EXPECT_FLOAT_EQ(X(), 12.0f);
		m_places.Draw(m_guest, 0.5f);
		EXPECT_FLOAT_EQ(X(), 12.0f);
	}

	TEST_F(DrawnPlacesTest, ATurnGoesTheShortWay)
	{
		Yaw() = 3.1f;
		Go(0.0f, -3.1f);
		m_places.Draw(m_guest, 0.5f);
		EXPECT_NEAR(std::abs(Yaw()), 3.14159f, 0.001f);
	}

	TEST_F(DrawnPlacesTest, WhatIsPutFarAwayIsThereAtOnce)
	{
		Go(50.0f, 0.0f);
		m_places.Draw(m_guest, 0.5f);
		EXPECT_FLOAT_EQ(X(), 50.0f);
	}

	TEST_F(DrawnPlacesTest, ASaveOrALoadBetweenTwoTurnsFindsTheRulesPlace)
	{
		Go(1.0f, 0.5f);
		m_places.Draw(m_guest, 0.5f);
		ASSERT_FLOAT_EQ(X(), 0.5f);
		m_places.Forget(m_guest);
		EXPECT_FLOAT_EQ(X(), 1.0f);
		EXPECT_FLOAT_EQ(Yaw(), 0.5f);
		// And it stays there for the rest of the turn.
		m_places.Draw(m_guest, 0.9f);
		EXPECT_FLOAT_EQ(X(), 1.0f);
	}

	TEST_F(DrawnPlacesTest, APauseEndsTheWayAtTheRulesPlace)
	{
		Go(1.0f, 0.0f);
		m_places.Draw(m_guest, 0.5f);
		// Turns go by in which nothing is moved.
		for (int turn = 0; turn < 3; turn++)
		{
			m_places.BeginTurn(m_guest);
			m_places.Draw(m_guest, 0.0f);
			EXPECT_FLOAT_EQ(X(), 1.0f);
			m_places.Draw(m_guest, 0.5f);
			EXPECT_FLOAT_EQ(X(), 1.0f);
		}
	}

	TEST_F(DrawnPlacesTest, ANewObjectDoesNotSlideToItsFirstPlace)
	{
		m_places.BeginTurn(m_guest);
		m_places.Made(Object);
		m_places.Move(m_guest, Object);
		X() = 2.0f;
		m_places.Draw(m_guest, 0.0f);
		EXPECT_FLOAT_EQ(X(), 2.0f);
		// Its place may come a turn late.
		Go(3.0f, 0.0f);
		m_places.Draw(m_guest, 0.5f);
		EXPECT_FLOAT_EQ(X(), 3.0f);
		Go(4.0f, 0.0f);
		m_places.Draw(m_guest, 0.5f);
		EXPECT_FLOAT_EQ(X(), 3.5f);
	}

	TEST_F(DrawnPlacesTest, NothingSlidesIntoADropshipOrOutOfIt)
	{
		// The game's place for what is aboard.
		constexpr float Nowhere = -1e38f;
		X() = 5.0f;
		Go(Nowhere, 0.0f);
		m_places.Draw(m_guest, 0.5f);
		EXPECT_FLOAT_EQ(X(), Nowhere);
		Go(6.0f, 0.0f);
		m_places.Draw(m_guest, 0.5f);
		EXPECT_FLOAT_EQ(X(), 6.0f);
	}

	TEST_F(DrawnPlacesTest, WhatMovedMeanwhileOrIsGoneIsLeftAlone)
	{
		Go(1.0f, 0.0f);
		m_places.Draw(m_guest, 0.5f);
		X() = 3.0f;
		m_places.BeginTurn(m_guest);
		EXPECT_FLOAT_EQ(X(), 3.0f);

		Go(4.0f, 0.0f);
		m_places.Draw(m_guest, 0.5f);
		m_living = 0;
		m_places.BeginTurn(m_guest);
		EXPECT_FLOAT_EQ(X(), 3.5f);
	}
} // namespace
