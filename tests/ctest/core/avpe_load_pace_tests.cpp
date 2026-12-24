#include "AVPE/LoadPace.h"

#include <gtest/gtest.h>

namespace
{
	using AVPE::LoadPace;

	TEST(LoadPace, TheStartRunsFreeUntilTheFirstPicture)
	{
		LoadPace pace;
		pace.Enable();
		EXPECT_TRUE(pace.IsStarting());
		EXPECT_EQ(pace.Field(), true);
		EXPECT_EQ(pace.Field(), std::nullopt);
		pace.Beat();
		EXPECT_FALSE(pace.IsStarting());
		EXPECT_EQ(pace.Field(), false);
	}

	TEST(LoadPace, ASlowFrameIsNoLoad)
	{
		LoadPace pace;
		pace.Enable();
		pace.Field();
		for (int frame = 0; frame < 5; frame++)
		{
			pace.Beat();
			for (u32 field = 1; field < LoadPace::QuietFields; field++)
				EXPECT_NE(pace.Field(), true);
		}
		EXPECT_EQ(pace.Field(), true);
		EXPECT_FALSE(pace.IsStarting());
	}

	TEST(LoadPace, ControlTestsKeepTheGuestsSpeed)
	{
		LoadPace pace;
		EXPECT_FALSE(pace.IsStarting());
		for (u32 field = 0; field < 2 * LoadPace::QuietFields; field++)
			EXPECT_EQ(pace.Field(), std::nullopt);
	}

	TEST(LoadPace, WhatTheGameCallsTellsTheStartOfALoad)
	{
		LoadPace pace;
		pace.Enable();
		pace.Frame();
		EXPECT_EQ(pace.Field(), std::nullopt);
		pace.ObserveEeExecution(AVPE::Symbol::SaveGame__8CProfileFPCcPCcii);
		EXPECT_EQ(pace.Field(), true);
		pace.Frame();
		EXPECT_EQ(pace.Field(), false);
		EXPECT_FALSE(LoadPace::ShouldInstrumentEePc(AVPE::Symbol::Process__12GInputDeviceFv));
	}

	TEST(LoadPace, ALevelsLoadWaitsOnlyInItsBriefing)
	{
		LoadPace pace;
		pace.Enable();
		pace.Frame();
		pace.Field();
		pace.ObserveEeExecution(LoadPace::LevelPc);
		EXPECT_EQ(pace.Field(), true);
		// The turning sign.
		pace.Frame();
		EXPECT_EQ(pace.Field(), std::nullopt);
		pace.ObserveEeExecution(LoadPace::BriefingWaitPc);
		EXPECT_EQ(pace.Field(), false);
		pace.ObserveEeExecution(LoadPace::BriefingWaitPc);
		EXPECT_EQ(pace.Field(), std::nullopt);
		// Enter: the rest of the level's objects.
		EXPECT_EQ(pace.Field(), true);
		pace.ObserveEeExecution(LoadPace::LevelEndPc);
		EXPECT_EQ(pace.Field(), std::nullopt);
		pace.Frame();
		EXPECT_EQ(pace.Field(), false);
		for (u32 field = 2; field < LoadPace::QuietFields; field++)
			EXPECT_EQ(pace.Field(), std::nullopt);
		EXPECT_EQ(pace.Field(), true);
	}
} // namespace
