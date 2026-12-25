// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

// The word in the corner while the game starts, as the system shows it in the window: a program's own pictures are taken before it is
// drawn. AVPE_TEST_WINDOW=1 opens the window, on a Mac, and the test wants a process of its own.

#include "TestWindow.h"
#include "WholeConsole.h"

#include "pcsx2/AVPE/LoadPace.h"
#include "pcsx2/ImGui/ImGuiManager.h"
#include "pcsx2/MTGS.h"

#include "imgui.h"

#include <gtest/gtest.h>

#include <array>
#include <cfloat>
#include <cmath>
#include <cstdlib>
#include <string>

namespace
{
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
	std::array<u32, Sign.size()> Bright(const TestWindow::Picture& picture, const Letters& letters)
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
} // namespace

TEST(LoadingSign, IsWholeFromTheFirstFrames)
{
	const char* const window = std::getenv("AVPE_TEST_WINDOW");
	if (!WholeConsole::Resources() || !window || std::string_view(window) != "1")
		GTEST_SKIP() << "AVPE_TEST_RESOURCES names no folder, or AVPE_TEST_WINDOW=1 allows no window";
	ASSERT_TRUE(TestWindow::Open());

	Letters letters;
	std::array<u32, Sign.size()> first{};
	u32 pictures = 0;
	WholeConsole::Run run;
	run.folder = std::filesystem::absolute(AVPE_TEST_SCRATCH_ROOT) / "loading-sign";
	run.on_graphics_card = run.as_the_player_has_it = true;
	run.speed = 1.0f;
	run.prepare = [] { AVPE::LoadPace::Process().Enable(); };
	// Long enough that more than 65536 corners were drawn, which a virtual Mac's card can lose.
	run.on_frame = [&](const u32 frame) {
		if (frame % 40 != 0)
			return true;
		const std::optional<TestWindow::Picture> picture = TestWindow::Look();
		if (!picture)
		{
			ADD_FAILURE() << "the system gave no picture of the window";
			return false;
		}
		if (letters.size == 0.0f)
			letters = Measure(static_cast<float>(picture->height));
		const std::array<u32, Sign.size()> bright = Bright(*picture, letters);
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
	TestWindow::Close();
}
