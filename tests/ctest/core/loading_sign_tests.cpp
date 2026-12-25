// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

// The word in the corner while the game starts, on the picture that a window gets. The test wants a process of its own. AVPE_TEST_WINDOW=1
// opens a window, on a Mac, and what the system shows there has to be the same picture.

#include "TestWindow.h"
#include "WholeConsole.h"

#include "pcsx2/AVPE/FinishedPicture.h"
#include "pcsx2/AVPE/LoadPace.h"
#include "pcsx2/ImGui/ImGuiManager.h"
#include "pcsx2/MTGS.h"

#include "imgui.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace
{
	using Picture = AVPE::FinishedPicture::Picture;

	constexpr std::string_view Sign = "Loading";

	// Where each letter begins, from the word's own start, and where the last ends.
	struct Letters
	{
		float size = 0.0f;
		std::array<float, Sign.size() + 1> at{};
	};

	Letters Measure(const float height)
	{
		Letters letters;
		letters.size = std::round(height / 30.0f);
		MTGS::RunOnGSThread([&letters] {
			for (size_t i = 1; i <= Sign.size(); i++)
				letters.at[i] = ImGuiManager::GetStandardFont()->CalcTextSizeA(letters.size, FLT_MAX, 0.0f, Sign.data(), Sign.data() + i).x;
		});
		MTGS::WaitGS(false);
		return letters;
	}

	// How many pixels of each letter are bright. The word ends its own height from the right and from the bottom.
	std::array<u32, Sign.size()> Bright(const Picture& picture, const Letters& letters)
	{
		std::array<u32, Sign.size()> count{};
		const u32 size = static_cast<u32>(letters.size);
		const float left = std::round(static_cast<float>(picture.width) - letters.at.back() - letters.size);
		for (size_t i = 0; i < Sign.size(); i++)
		{
			for (u32 y = picture.height - size * 2; y < picture.height - size; y++)
				for (u32 x = static_cast<u32>(left + letters.at[i]); x < static_cast<u32>(left + letters.at[i + 1]); x++)
					count[i] += ((picture.pixels[y * picture.width + x] >> 8) & 0xFF) > 100;
		}
		return count;
	}

#ifdef __APPLE__
	// The most that a colour of a pixel differs, of what the system shows.
	u32 Difference(const Picture& picture, const TestWindow::Picture& window)
	{
		if (picture.width != window.width || picture.height != window.height)
			return 256;
		u32 most = 0;
		for (size_t i = 0; i < picture.pixels.size(); i++)
		{
			for (u32 colour = 0; colour < 3; colour++)
			{
				const s32 ours = (picture.pixels[i] >> (colour * 8)) & 0xFF;
				const s32 theirs = (window.pixels[i] >> ((2 - colour) * 8)) & 0xFF;
				most = std::max(most, static_cast<u32>(std::abs(ours - theirs)));
			}
		}
		return most;
	}
#endif
} // namespace

TEST(LoadingSign, IsWholeFromTheFirstFrames)
{
	if (!WholeConsole::Resources())
		GTEST_SKIP() << "AVPE_TEST_RESOURCES names no folder";
	const char* const chosen = std::getenv("AVPE_TEST_WINDOW");
	const bool window = chosen && std::string_view(chosen) == "1";
#ifdef __APPLE__
	if (window)
		ASSERT_TRUE(TestWindow::Open());
#endif

	Letters letters;
	std::array<u32, Sign.size()> first{};
	u32 pictures = 0;
	Picture picture{};
	WholeConsole::Run run;
	run.folder = std::filesystem::absolute(AVPE_TEST_SCRATCH_ROOT) / "loading-sign";
	run.on_graphics_card = run.as_the_player_has_it = true;
	run.speed = 1.0f;
	run.scale = 3.0f;
	run.prepare = [] { AVPE::LoadPace::Process().Enable(); };
	// Long enough that more than 65536 corners were drawn, which a virtual Mac's card can lose.
	run.on_frame = [&](const u32 frame) {
		if (frame == 60)
			WholeConsole::TakePicture(run.folder / "shown.png");
		if (frame % 40 == 36) // close to the look at the window: the console changes its words now and then
			MTGS::RunOnGSThread([&picture] { AVPE::FinishedPicture::Process().Ask([&picture](Picture shown) { picture = std::move(shown); }); });
		if (frame % 40 != 0)
			return true;
		MTGS::WaitGS(false);
		if (picture.pixels.empty())
		{
			ADD_FAILURE() << "nothing was handed over";
			return false;
		}
		if (letters.size == 0.0f)
			letters = Measure(static_cast<float>(picture.height));
		const std::array<u32, Sign.size()> bright = Bright(picture, letters);
#ifdef __APPLE__
		if (window)
		{
			const std::optional<TestWindow::Picture> seen = TestWindow::Look();
			if (!seen)
			{
				ADD_FAILURE() << "the system gave no picture of the window";
				return false;
			}
			const u32 difference = Difference(picture, *seen);
			std::printf("frame %u: the window's picture differs by at most %u of 255\n", frame, difference);
			EXPECT_LE(difference, 2u) << "frame " << frame;
		}
#endif
		if (pictures++ == 0)
			first = bright;
		for (size_t i = 0; i < Sign.size(); i++)
		{
			EXPECT_GT(bright[i], letters.size / 2.0f) << "frame " << frame << ", letter " << Sign[i];
			EXPECT_EQ(bright[i], first[i]) << "frame " << frame << ", letter " << Sign[i];
		}
		return frame < 1800;
	};
	EXPECT_EQ(WholeConsole::Play(run), "");
	EXPECT_EQ(pictures, 45u);
#ifdef __APPLE__
	TestWindow::Close();
#endif
}
