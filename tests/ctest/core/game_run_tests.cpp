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
// AVPE_TEST_RENDERER=vulkan draws through MoltenVK on a Mac, not by Metal.
// AVPE_TEST_SPEED=1 keeps to the game's own speed; else ten times that, where the computer can.
// What it makes goes to the working directory.

#include "WholeConsole.h"

#include "pcsx2/AVPE/FramePace.h"
#include "pcsx2/AVPE/GuestClock.h"
#include "pcsx2/AVPE/LoadPace.h"
#include "pcsx2/AVPE/NativeSaveCalls.h"
#include "pcsx2/AVPE/QuickSave.h"
#include "pcsx2/GS/Renderers/Common/GSDevice.h"
#include "pcsx2/MTGS.h"
#include "pcsx2/Memory.h"
#include "pcsx2/R5900.h"
#include "pcsx2/SIO/Pad/Pad.h"
#include "pcsx2/SIO/Pad/PadDualshock2.h"
#include "pcsx2/VMManager.h"

#include "common/HostSys.h"
#include "common/Threading.h"

#include <gtest/gtest.h>

#ifdef __APPLE__
#include <libproc.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <mach/task_policy.h>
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
			m_late += took > 1000.0 / 60.0 * 1.5;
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

		// Of the whole process so far. Other programs change the time and the cycles, never the instructions.
		static std::string Work()
		{
#ifdef __APPLE__
			rusage_info_v4 usage{};
			if (proc_pid_rusage(getpid(), RUSAGE_INFO_V4, reinterpret_cast<rusage_info_t*>(&usage)) != 0)
				return {};
			mach_timebase_info_data_t unit{};
			mach_timebase_info(&unit);
			const double busy = static_cast<double>(usage.ri_user_time + usage.ri_system_time) * unit.numer / unit.denom / 1e9;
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

// How long the graphics card has worked since the last time this was asked, from the second time on.
static std::string CardWork()
{
	float milliseconds = 0.0f;
	MTGS::RunOnGSThread([&] {
		milliseconds = g_gs_device->GetAndResetAccumulatedGPUTime();
		g_gs_device->SetGPUTimingEnabled(true);
	});
	MTGS::WaitGS(false);
	char text[48];
	std::snprintf(text, sizeof(text), ", graphics card %.1f ms", milliseconds);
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
	if (Is("AVPE_TEST_SPEED", "1"))
		run.speed = 1.0f;
#ifdef __APPLE__
	// A program that no window belongs to is woken up to 75 ms late there, which no player's is.
	task_qos_policy on_time{.task_latency_qos_tier = LATENCY_QOS_TIER_0, .task_throughput_qos_tier = THROUGHPUT_QOS_TIER_UNSPECIFIED};
	if (task_policy_set(mach_task_self(), TASK_BASE_QOS_POLICY, reinterpret_cast<task_policy_t>(&on_time), TASK_QOS_POLICY_COUNT) != KERN_SUCCESS)
		std::puts("this Mac wakes the program late");
	const u64 before_sleep = GetCPUTicks();
	Threading::Sleep(12);
	std::printf("a sleep of 12 ms took %.1f\n", static_cast<double>(GetCPUTicks() - before_sleep) * 1000.0 / static_cast<double>(GetTickFrequency()));
#endif
	run.prepare = [&] {
		std::filesystem::create_directories(run.folder / "saves");
		AVPE::NativeSaveCalls::Process().Use((run.folder / "saves").string());
		AVPE::QuickSave::Process().EnableAutosaves(false);
		AVPE::LoadPace::Process().Enable();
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
}
