#include "AVPE/StartScene.h"

#include "WholeConsole.h"

#include "pcsx2/AVPE/FinishedPicture.h"
#include "pcsx2/AVPE/LoadPace.h"
#include "pcsx2/MTGS.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

namespace
{
	using AVPE::StartScene;

	TEST(StartScene, FillsAnyWindowWithoutStretching)
	{
		const StartScene::Part same = StartScene::Filling(1280, 720, 1920.0f, 1080.0f);
		EXPECT_FLOAT_EQ(same.left, 0.0f);
		EXPECT_FLOAT_EQ(same.bottom, 1.0f);
		// A window half as wide sees the middle half of it, in all its height.
		const StartScene::Part narrow = StartScene::Filling(1280, 720, 640.0f, 720.0f);
		EXPECT_FLOAT_EQ(narrow.left, 0.25f);
		EXPECT_FLOAT_EQ(narrow.right, 0.75f);
		EXPECT_FLOAT_EQ(narrow.top, 0.0f);
		const StartScene::Part low = StartScene::Filling(1280, 720, 1280.0f, 360.0f);
		EXPECT_FLOAT_EQ(low.top, 0.25f);
		EXPECT_FLOAT_EQ(low.bottom, 0.75f);
		EXPECT_FLOAT_EQ(low.left, 0.0f);
	}
} // namespace

// The test wants a process of its own, as each with a whole console does.
TEST(StartSceneInTheWindow, CoversTheFirstPictureAndGoesWhenTheGameShowsSomething)
{
	if (!WholeConsole::Resources())
		GTEST_SKIP() << "AVPE_TEST_RESOURCES names no folder";
	static constexpr u32 Orange = 0xFF1080F0u;
	WholeConsole::Run run;
	run.folder = std::filesystem::absolute(AVPE_TEST_SCRATCH_ROOT) / "start-scene";
	run.on_graphics_card = run.as_the_player_has_it = true;
	run.speed = 1.0f;
	run.prepare = [] {
		AVPE::LoadPace::Process().Enable();
		StartScene::Process().Show(std::make_shared<const StartScene::Picture>(
			StartScene::Picture{.width = 64, .height = 64, .pixels = std::vector<u32>(64 * 64, Orange)}));
		// Asked before there is a picture, so that the first one comes.
		EXPECT_FALSE(StartScene::Process().IsPresented());
	};
	AVPE::FinishedPicture::Picture picture{};
	const auto ask = [&picture] {
		picture = {};
		MTGS::RunOnGSThread([&picture] { AVPE::FinishedPicture::Process().Ask([&picture](AVPE::FinishedPicture::Picture shown) { picture = std::move(shown); }); });
	};
	// How many of its pixels are the scene's.
	const auto covered = [&picture] { return std::ranges::count(picture.pixels, Orange); };
	run.on_frame = [&](const u32 frame) {
		if (frame == 1 || frame == 30)
			ask();
		if (frame == 20 || frame == 60)
		{
			MTGS::WaitGS(false);
			EXPECT_GT(picture.pixels.size(), 0u) << "frame " << frame;
			if (frame == 20)
				EXPECT_EQ(covered(), static_cast<ptrdiff_t>(picture.pixels.size()));
			else
				EXPECT_EQ(covered(), 0);
		}
		if (frame == 20)
		{
			EXPECT_TRUE(StartScene::Process().IsPresented());
			AVPE::LoadPace::Process().Beat();
			MTGS::WaitGS(false);
			std::this_thread::sleep_for(StartScene::Fade * 2);
		}
		return frame < 60;
	};
	EXPECT_EQ(WholeConsole::Play(run), "");
}
