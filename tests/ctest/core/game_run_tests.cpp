// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

// The game itself, played by steps from a file, to hold one computer's run against another's. Never on a hosted
// computer: it needs the player's disc.
//
// AVPE_TEST_DISC names the disc, AVPE_TEST_STEPS the steps, one a line, with the console's frame it is due at:
//
//     120 pad cross start    these buttons are down from now on; none for none of them
//     200-900/60 tap start   pressed at frame 200, 260 and so on; any step can be repeated so
//     300 picture title      title.png, of the next picture shown; p300.png where it has no name
//     300 memory title       title.bin, the main processor's memory
//     400 keep title         title.p2s, the console as it is; 'back title' goes on from there
//     500 save / 900 load    the port's quick save and quick load
//     1000 end
//
// AVPE_TEST_CLOCK=device runs the game as the program does, at 60 frames and as fast as the computer's processor is; else at 30
// by the PS2's clock, the same each time.
// AVPE_TEST_SCALE=3 draws on the graphics card at that many times the PS2's resolution; else in software.
// AVPE_TEST_RENDERER=metal draws by Metal on a Mac, not through MoltenVK.
// AVPE_TEST_LOOK=1 puts light and soft mist on the world, which only Vulkan can. Without 0 plants are as light as their ground.
// AVPE_TEST_PLAYER=1 has the filter, the smooth edges and the finer textures that a player who chose nothing has.
// AVPE_TEST_SPEED=1 keeps to the game's own speed; else ten times that, where the computer can.
// AVPE_TEST_WINDOW=1 shows it in a window on a Mac, at the resolution and with the look that the program has there by itself.
// What it makes goes to the working directory.

#include "TestWindow.h"
#include "WholeConsole.h"

#include "pcsx2/AVPE/DecorFog.h"
#include "pcsx2/AVPE/FramePace.h"
#include "pcsx2/AVPE/GuestClock.h"
#include "pcsx2/AVPE/LoadPace.h"
#include "pcsx2/AVPE/NativeSaveCalls.h"
#include "pcsx2/AVPE/QuickSave.h"
#include "pcsx2/AVPE/WorldLight.h"
#include "pcsx2/GS/Renderers/Common/GSDevice.h"
#include "pcsx2/GS/Renderers/HW/DrawProbe.h"
#include "pcsx2/MTGS.h"
#include "pcsx2/Memory.h"
#include "pcsx2/PerformanceMetrics.h"
#include "pcsx2/R5900.h"
#include "pcsx2/SIO/Pad/Pad.h"
#include "pcsx2/SIO/Pad/PadDualshock2.h"
#include "pcsx2/VMManager.h"
#ifdef __APPLE__
#include "pcsx2-avpe/RenderScale.h"
#endif

#include "common/HostSys.h"
#include "common/Threading.h"

#include <gtest/gtest.h>

#ifdef __APPLE__
#include <libproc.h>
#include <mach/mach_time.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
	struct Step
	{
		u32 frame;
		std::string name;
		std::vector<std::string> words;
	};

	std::vector<Step> ReadSteps(const char* const file)
	{
		constexpr u32 TapLength = 6; // frames
		std::vector<Step> steps;
		std::ifstream lines(file);
		for (std::string line; std::getline(lines, line);)
		{
			std::istringstream words(line);
			u32 frame = 0;
			if (!(words >> frame))
				continue;
			u32 last = frame, every = 1;
			char mark = 0;
			if (words.peek() == '-')
				words >> mark >> last >> mark >> every;
			Step step;
			words >> step.name;
			for (std::string word; words >> word;)
				step.words.push_back(word);
			for (step.frame = frame; step.frame <= last; step.frame += std::max(every, 1u))
			{
				steps.push_back(step);
				if (step.name != "tap")
					continue;
				steps.back().name = "pad";
				steps.push_back({step.frame + TapLength, "pad", {}});
			}
		}
		std::ranges::stable_sort(steps, {}, &Step::frame);
		return steps;
	}

	void HoldButtons(const std::vector<std::string>& names)
	{
		// In the order of PadDualshock2::Inputs.
		constexpr std::array all = {"up", "right", "down", "left", "triangle", "circle", "cross", "square", "select", "start", "l1",
			"l2", "r1", "r2", "l3", "r3", "analog", "pressure", "lup", "lright", "ldown", "lleft"};
		for (u32 i = 0; i < all.size(); i++)
			Pad::SetControllerState(0, i, std::ranges::find(names, all[i]) != names.end() ? 1.0f : 0.0f);
	}

	bool Is(const char* const variable, const std::string_view value)
	{
		const char* const chosen = std::getenv(variable);
		return chosen && value == chosen;
	}

	// How long the frames took, for each second of the game.
	class FrameTimes
	{
	public:
		void Step()
		{
			const Clock::time_point now = Clock::now();
			const double took = std::chrono::duration<double, std::milli>(now - std::exchange(m_last, now)).count();
			m_longest = std::max(m_longest, took);
			const bool late = took > 1000.0 / 60.0 * 1.5;
			m_late += late;
			Explain(late ? took : 0.0);
		}
		std::string Second()
		{
			char text[80];
			std::snprintf(text, sizeof(text), "%.1f s, longest %.1f ms, late %u",
				std::chrono::duration<double>(m_last - m_start).count(), std::exchange(m_longest, 0.0), std::exchange(m_late, 0u));
			return text + Work();
		}

	private:
		using Clock = std::chrono::steady_clock;

#ifdef __APPLE__
		static rusage_info_v4 Usage()
		{
			rusage_info_v4 usage{};
			proc_pid_rusage(getpid(), RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t*>(&usage));
			return usage;
		}
		static double Milliseconds(const u64 ticks)
		{
			mach_timebase_info_data_t unit{};
			mach_timebase_info(&unit);
			return static_cast<double>(ticks) * unit.numer / unit.denom / 1e6;
		}
#endif

		// Where a late frame's time went: its threads' work, or their wait for a processor that other programs had. The rest is sleep.
		void Explain([[maybe_unused]] const double took)
		{
#ifdef __APPLE__
			const rusage_info_v4 now = Usage();
			const rusage_info_v4 last = std::exchange(m_usage, now);
			if (took > 0.0)
			{
				const u64 busy = now.ri_user_time + now.ri_system_time - last.ri_user_time - last.ri_system_time;
				std::printf("late: %.1f ms, all threads busy for %.1f, waiting for a processor for %.1f, %llu KB read, %llu page faults\n", took,
					Milliseconds(busy), Milliseconds(now.ri_runnable_time - last.ri_runnable_time) - Milliseconds(busy),
					static_cast<unsigned long long>((now.ri_diskio_bytesread - last.ri_diskio_bytesread) >> 10),
					static_cast<unsigned long long>(now.ri_pageins - last.ri_pageins));
			}
#endif
		}

		// Of the whole process so far. Other programs change the time and the cycles, never the instructions.
		static std::string Work()
		{
#ifdef __APPLE__
			const rusage_info_v4 usage = Usage();
			const double busy = Milliseconds(usage.ri_user_time + usage.ri_system_time) / 1000.0;
			char text[160];
			std::snprintf(text, sizeof(text), ", busy %.1f s, %llu instructions, %llu cycles, at most %llu MB", busy,
				static_cast<unsigned long long>(usage.ri_instructions), static_cast<unsigned long long>(usage.ri_cycles),
				static_cast<unsigned long long>(usage.ri_lifetime_max_phys_footprint >> 20));
			return text;
#else
			return {};
#endif
		}

		const Clock::time_point m_start = Clock::now();
		Clock::time_point m_last = m_start;
		double m_longest = 0.0;
		u32 m_late = 0;
#ifdef __APPLE__
		rusage_info_v4 m_usage = Usage();
#endif
	};

	u64 Checksum(const u8* const bytes, const size_t size)
	{
		u64 sum = 14695981039346656037u;
		for (size_t i = 0; i < size; i += 8)
			sum = (sum ^ *reinterpret_cast<const u64*>(bytes + i)) * 1099511628211u;
		return sum;
	}

	// False ends the run.
	bool Take(const Step& step)
	{
		const std::string name = step.words.empty() ? "p" + std::to_string(step.frame) : step.words[0];
		if (step.name == "pad")
			HoldButtons(step.words);
		else if (step.name == "picture")
			WholeConsole::TakePicture(std::filesystem::absolute(name + ".png"));
		else if (step.name == "probe")
			MTGS::RunOnGSThread([] { DrawProbe::s_frames = 3; });
		else if (step.name == "memory")
			std::ofstream(name + ".bin", std::ios::binary).write(reinterpret_cast<const char*>(eeMem->Main), Ps2MemSize::MainRam);
		else if (step.name == "keep")
			VMManager::SaveState((name + ".p2s").c_str(), false, false, [](const std::string& error) { ADD_FAILURE() << error; });
		else if (step.name == "back")
			EXPECT_TRUE(VMManager::LoadState((name + ".p2s").c_str()));
		else if (step.name == "save")
			AVPE::QuickSave::Process().Save();
		else if (step.name == "load")
			AVPE::QuickSave::Process().Load();
		else if (step.name == "end")
			return false;
		else
			ADD_FAILURE() << "no such step: " << step.name;
		return true;
	}
} // namespace

// What a frame cost the graphics card lately, and how much of its time that is; both count from the second time this is asked.
static std::string CardWork()
{
	MTGS::RunOnGSThread([] { g_gs_device->SetGPUTimingEnabled(true); });
	char text[64];
	std::snprintf(text, sizeof(text), ", graphics card %.2f ms a frame, %.0f %%", PerformanceMetrics::GetGPUAverageTime(), PerformanceMetrics::GetGPUUsage());
	return text;
}

TEST(GameRun, Steps)
{
	const char* const disc = std::getenv("AVPE_TEST_DISC");
	const char* const file = std::getenv("AVPE_TEST_STEPS");
	if (!WholeConsole::Resources() || !disc || !file)
		GTEST_SKIP() << "AVPE_TEST_RESOURCES, AVPE_TEST_DISC and AVPE_TEST_STEPS name what to play";

	const std::vector<Step> steps = ReadSteps(file);
	ASSERT_FALSE(steps.empty());
	size_t next = 0;
	FrameTimes times;
	WholeConsole::Run run;
	run.disc = disc;
	run.folder = std::filesystem::absolute("console");
	if (const char* const scale = std::getenv("AVPE_TEST_SCALE"); scale && *scale)
	{
		run.on_graphics_card = true;
		run.scale = std::strtof(scale, nullptr);
	}
	run.as_the_player_has_it = Is("AVPE_TEST_PLAYER", "1");
	if (Is("AVPE_TEST_SPEED", "1"))
		run.speed = 1.0f;
#ifdef __APPLE__
	const u64 before_sleep = GetCPUTicks();
	Threading::Sleep(12);
	std::printf("a sleep of 12 ms took %.1f\n", static_cast<double>(GetCPUTicks() - before_sleep) * 1000.0 / static_cast<double>(GetTickFrequency()));
#endif
#ifdef __APPLE__
	if (Is("AVPE_TEST_WINDOW", "1"))
	{
		ASSERT_TRUE(TestWindow::Open());
		const u32 height = TestWindow::Get()->surface_height;
		run.on_graphics_card = run.as_the_player_has_it = true;
		run.scale = static_cast<float>(AVPE::RenderScale::ForSurfaceHeight(height));
		std::printf("a window of %u to %u, drawn at %.0f times the PS2's resolution\n", TestWindow::Get()->surface_width, height, run.scale);
	}
	bool was_seen = true;
#endif
	run.prepare = [&] {
		std::filesystem::create_directories(run.folder / "saves");
		AVPE::NativeSaveCalls::Process().Use((run.folder / "saves").string());
		AVPE::QuickSave::Process().EnableAutosaves(false);
		AVPE::LoadPace::Process().Enable();
		AVPE::WorldLight::Process().TurnOn(Is("AVPE_TEST_LOOK", "1"), Is("AVPE_TEST_LOOK", "1"));
		AVPE::DecorFog::Process().TurnOn(!Is("AVPE_TEST_LOOK", "0"));
		if (Is("AVPE_TEST_CLOCK", "device"))
		{
			AVPE::GuestClock::RunAtDeviceSpeed();
			AVPE::FramePace::Process().RunAtSixty(true);
		}
		else
		{
			AVPE::FramePace::Process().IgnoreHost();
		}
	};
	run.on_frame = [&](const u32 frame) {
		times.Step();
		AVPE::QuickSave::Process().Tick();
#ifdef __APPLE__
		if (const bool seen = !TestWindow::Get() || TestWindow::IsSeen(); seen != std::exchange(was_seen, seen))
			std::printf("frame %u: the window is %s\n", frame, seen ? "seen" : "covered");
#endif
		if (frame % 60 == 0)
		{
			std::printf("frame %u: %s%s, cycle %llu, memory %016llx\n", frame, times.Second().c_str(), run.on_graphics_card ? CardWork().c_str() : "",
				static_cast<unsigned long long>(cpuRegs.cycle), static_cast<unsigned long long>(Checksum(eeMem->Main, Ps2MemSize::MainRam)));
			std::fflush(stdout);
		}
		for (; next < steps.size() && steps[next].frame <= frame; next++)
		{
			std::printf("frame %u: %s\n", frame, steps[next].name.c_str());
			if (!Take(steps[next]))
				return false;
		}
		return next < steps.size();
	};
	EXPECT_EQ(WholeConsole::Play(run), "");
#ifdef __APPLE__
	TestWindow::Close();
#endif
}
