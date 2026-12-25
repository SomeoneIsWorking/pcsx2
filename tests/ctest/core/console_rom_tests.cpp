// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

// The whole console starts this port's own ROM, without a disc, up to its picture: both processors on their
// recompilers, the interrupts, the calls between the two processors, the transfers and the software renderer.

#include "WholeConsole.h"

#include "pcsx2/GS/Renderers/Common/GSRenderer.h"
#include "pcsx2/MTGS.h"
#include "pcsx2/R5900.h"

#include <gtest/gtest.h>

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
