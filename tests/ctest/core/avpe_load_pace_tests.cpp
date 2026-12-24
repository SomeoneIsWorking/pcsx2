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
} // namespace

TEST(LoadPaceTest, TheStartOfALoadIsKnownFromWhatTheGameCalls)
{
	EXPECT_TRUE(LoadPace::IsWorkPc(AVPE::Symbol::ShellLoadLevel__6CShellFPCc));
	EXPECT_TRUE(LoadPace::IsWorkPc(AVPE::Symbol::SaveGame__8CProfileFPCcPCcii));
	EXPECT_FALSE(LoadPace::IsWorkPc(AVPE::Symbol::Process__12GInputDeviceFv));
}
