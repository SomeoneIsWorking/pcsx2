// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

// The whole console starts this port's own ROM, without a disc, up to its picture: both processors on their
// recompilers, the interrupts, the calls between the two processors, the transfers and the software renderer.

#include "WholeConsole.h"

#include "pcsx2/AVPE/FinishedPicture.h"
#include "pcsx2/AVPE/RomCover.h"
#include "pcsx2/GS/Renderers/Common/GSRenderer.h"
#include "pcsx2/MTGS.h"
#include "pcsx2/R5900.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <set>

namespace
{
	// The picture memory of the graphics chip, which the software renderer writes itself.
	size_t ColoursInPictureMemory()
	{
		size_t count = 0;
		MTGS::RunOnGSThread([&count] {
			const u32* const words = g_gs_renderer->m_mem.vm32();
			count = std::set<u32>(words, words + GSLocalMemory::m_vmsize / sizeof(u32)).size();
		});
		MTGS::WaitGS(false);
		return count;
	}
} // namespace

TEST(CoveredRom, APlayerNeverSeesItsPicture)
{
	if (!WholeConsole::Resources())
		GTEST_SKIP() << "AVPE_TEST_RESOURCES names no folder";

	const std::filesystem::path folder = std::filesystem::absolute(AVPE_TEST_SCRATCH_ROOT) / "console-rom-covered";
	size_t bright = 0;
	size_t shown = 0;
	size_t colours = 0;
	u32 no_game = 0;
	WholeConsole::Run run;
	run.folder = folder;
	run.prepare = [&] { AVPE::RomCover::Process().Use([&] { no_game++; }); };
	run.on_frame = [&](const u32 frame) {
		MTGS::RunOnGSThread([&] {
			AVPE::FinishedPicture::Process().Ask([&](const AVPE::FinishedPicture::Picture& picture) {
				shown++;
				bright += std::ranges::count_if(picture.pixels, [](const u32 pixel) { return (pixel & 0xFFFFFF) != 0; });
			});
		});
		return frame < 600;
	};
	run.at_end = [&] { colours = ColoursInPictureMemory(); };
	ASSERT_EQ(WholeConsole::Play(run), "");

	EXPECT_EQ(no_game, 1u);
	EXPECT_TRUE(WholeConsole::Said("found no game to start: [openbios:osd] drive")); // which the checks of the packages look for
	EXPECT_GT(colours, 2u) << "the ROM drew nothing, so nothing was hidden";
	EXPECT_GT(shown, 100u);
	EXPECT_EQ(bright, 0u);
}

TEST(ConsoleRom, StartsUpToItsPicture)
{
	if (!WholeConsole::Resources())
		GTEST_SKIP() << "AVPE_TEST_RESOURCES names no folder";

	constexpr u32 frames = 600;
	const std::filesystem::path folder = std::filesystem::absolute(AVPE_TEST_SCRATCH_ROOT) / "console-rom";
	const std::filesystem::path picture = folder / "boot-screen.png";
	std::filesystem::remove(picture);
	size_t colours = 0;
	WholeConsole::Run run;
	run.folder = folder;
	run.on_frame = [&](const u32 frame) {
		if (frame == frames - 60)
			WholeConsole::TakePicture(picture);
		return frame < frames;
	};
	run.at_end = [&] {
		EXPECT_EQ(Cpu, &recCpu);
		colours = ColoursInPictureMemory();
	};
	ASSERT_EQ(WholeConsole::Play(run), "");

	EXPECT_TRUE(WholeConsole::Said("[openbios:ee] OpenPS2BIOS"));
	EXPECT_TRUE(WholeConsole::Said("[openbios:osd] drive")); // which the second processor tells it
	EXPECT_FALSE(WholeConsole::Said("fatal"));
	EXPECT_FALSE(WholeConsole::Said("unsupported"));
	EXPECT_GT(colours, 2u) << "nothing was drawn";
	EXPECT_TRUE(std::filesystem::exists(picture));
}
