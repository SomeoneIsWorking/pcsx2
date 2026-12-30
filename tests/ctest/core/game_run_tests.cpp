// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

// The game itself on its way to one place and some seconds there, to hold one computer's run against another's. Never on a hosted
// computer: it needs the player's disc.
//
// It is brought there by commands (AVPE/GameCommands.h), each given once the game says that it takes it, and its frames are counted
// from there on. Where it did not get there in three minutes it says what the game showed last.
//
// AVPE_TEST_DISC names the disc. AVPE_TEST_LEVEL=M1 is the level; without one the frames are counted from the start, as the console
// ROM alone wants it, which needs no player's disc.
// AVPE_TEST_LOAD=1 loads the quick save of the profile in console/saves, once the level runs.
// AVPE_TEST_SAVE=1 makes a quick save there and loads it.
// AVPE_TEST_PROFILE names the profile, else "Test", which is made where there is none.
// AVPE_TEST_FRAMES says how many frames are counted, else 1800.
// AVPE_TEST_BATTLES=1 looks at the last battle every 150 frames, so that a fight stays in the picture: work for the graphics.
//
// AVPE_TEST_CLOCK=device runs the game as the program does, at 60 frames and as fast as the computer's processor is; else at 30
// by the PS2's clock, the same each time up to a quick save or load, whose steps go by the computer's clock.
// AVPE_TEST_SCALE=3 draws on the graphics card at that many times the PS2's resolution; else in software.
// AVPE_TEST_RENDERER=metal draws by Metal on a Mac, not through MoltenVK.
// AVPE_TEST_LOOK=1 puts light and soft mist on the world, which only Vulkan can. Without 0 plants are as light as their ground.
// AVPE_TEST_PLAYER=1 has the filter, the smooth edges and the finer textures that a player who chose nothing has.
// AVPE_TEST_SPEED=1 keeps to the game's own speed; else ten times that, where the computer can.
// AVPE_TEST_RECORD=1 keeps the last seconds from the place on and writes them at the end, as last-seconds.avi: what that costs.
// AVPE_TEST_WINDOW=1 shows it in a window on a Mac, at the resolution and with the look that the program has there by itself.
// What it makes goes to the working directory.

#include "TestWindow.h"
#include "WholeConsole.h"

#include "pcsx2/AVPE/ClipRecorder.h"
#include "pcsx2/AVPE/DecorFog.h"
#include "pcsx2/AVPE/FramePace.h"
#include "pcsx2/AVPE/GameCommands.h"
#include "pcsx2/AVPE/GuestClock.h"
#include "pcsx2/AVPE/LoadPace.h"
#include "pcsx2/AVPE/NativeSaveCalls.h"
#include "pcsx2/AVPE/QuickSave.h"
#include "pcsx2/AVPE/WorldLight.h"
#include "pcsx2/GS/Renderers/Common/GSDevice.h"
#include "pcsx2/MTGS.h"
#include "pcsx2/Memory.h"
#include "pcsx2/PerformanceMetrics.h"
#include "pcsx2/R5900.h"
#ifdef __APPLE__
#include "pcsx2-avpe/RenderScale.h"
#endif

#include "common/HostSys.h"
#include "common/Threading.h"

#include <lucent/clip.h>

#include <gtest/gtest.h>

#ifdef __APPLE__
#include <libproc.h>
#include <mach/mach_time.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <utility>

namespace
{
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

	std::string ValueOf(const char* const variable, const char* const otherwise)
	{
		const char* const chosen = std::getenv(variable);
		return chosen && *chosen ? chosen : otherwise;
	}

	// From the start to the place where the frames count.
	class Way
	{
	public:
		using Commands = AVPE::GameCommands;
		using Screen = Commands::Screen;

		// Once a frame. Whether the game is there.
		bool Step(const u32 frame)
		{
			if (m_there || m_level.empty())
				return true;
			const Commands::State state = Commands::See();
			if (state.screen != std::exchange(m_screen, state.screen))
			{
				std::printf("way %u: the game shows: %s\n", frame, std::string(Commands::NameOf(state.screen)).c_str());
				std::fflush(stdout);
			}
			// Asked again on the next frame where it is refused: a briefing or an intro takes nothing in its first moments.
			m_refusal = Next(state);
			return m_there;
		}
		std::string Where() const
		{
			return std::string(Commands::NameOf(m_screen)) + (m_refusal.has_value() ? ", refused: " + *m_refusal : "");
		}

	private:
		Commands::Refusal Next(const Commands::State& state)
		{
			if (state.failed != 0)
				return "the quick save or its load failed";
			switch (state.screen)
			{
				case Screen::Film:
				case Screen::Briefing:
				case Screen::Intro:
					return state.save_busy ? Commands::Refusal() : Commands::GoOn(Commands::NameOf(state.screen));
				case Screen::Demo:
				case Screen::Menu:
					if (state.profile != m_profile)
						return Once(m_profile_asked, [this] { return Commands::UseProfile(m_profile); });
					return Once(m_level_asked, [this] { return Commands::OpenLevel(m_level); });
				case Screen::Mission:
					// The save may be of another level.
					if (state.save_busy || (state.loaded == 0 && state.level != m_level))
						return {};
					if (m_saves && state.saved == 0)
						return Commands::Save();
					if ((m_saves || m_loads) && state.loaded == 0)
						return Commands::Load();
					m_there = true;
					return {};
				default:
					return {};
			}
		}
		template <typename Command>
		static Commands::Refusal Once(bool& asked, const Command& command)
		{
			if (asked)
				return {};
			Commands::Refusal refusal = command();
			asked = !refusal.has_value();
			return refusal;
		}

		const std::string m_level = ValueOf("AVPE_TEST_LEVEL", "");
		const std::string m_profile = ValueOf("AVPE_TEST_PROFILE", "Test");
		const bool m_loads = Is("AVPE_TEST_LOAD", "1");
		const bool m_saves = Is("AVPE_TEST_SAVE", "1");
		Screen m_screen = Screen::Starting;
		Commands::Refusal m_refusal;
		bool m_profile_asked = false;
		bool m_level_asked = false;
		bool m_there = false;
	};
} // namespace

// What a frame cost the graphics card lately, and how much of its time that is; both count from the second time this is asked.
static std::string CardWork()
{
	MTGS::RunOnGSThread([] { g_gs_device->SetGPUTimingEnabled(true); });
	char text[64];
	std::snprintf(text, sizeof(text), ", graphics card %.2f ms a frame, %.0f %%", PerformanceMetrics::GetGPUAverageTime(), PerformanceMetrics::GetGPUUsage());
	return text;
}

TEST(GameRun, FromOnePlaceOn)
{
	const char* const disc = std::getenv("AVPE_TEST_DISC");
	if (!WholeConsole::Resources() || !disc)
		GTEST_SKIP() << "AVPE_TEST_RESOURCES and AVPE_TEST_DISC name what to play";

	constexpr u32 LongestWay = 3 * 60 * 60; // frames
	constexpr u32 PictureTime = 10; // until a picture that was asked for is there
	constexpr u32 BattleEvery = 150;
	const u32 frames = static_cast<u32>(std::strtoul(ValueOf("AVPE_TEST_FRAMES", "1800").c_str(), nullptr, 10));
	const bool battles = Is("AVPE_TEST_BATTLES", "1");
	const bool records = Is("AVPE_TEST_RECORD", "1");
	Way way;
	u32 arrived = 0;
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
		const u32 width = TestWindow::Get()->surface_width;
		const u32 height = TestWindow::Get()->surface_height;
		run.on_graphics_card = run.as_the_player_has_it = true;
		run.scale = static_cast<float>(AVPE::RenderScale::ForSurface(width, height));
		std::printf("a window of %u to %u, drawn at %.0f times the PS2's resolution\n", width, height, run.scale);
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
		if (arrived == 0)
		{
			if (frame % 60 == 0)
			{
				std::printf("way %u: %s\n", frame, times.Second().c_str());
				std::fflush(stdout);
			}
			if (!way.Step(frame))
			{
				if (frame == LongestWay)
				{
					ADD_FAILURE() << "after " << frame << " frames the game shows: " << way.Where();
					WholeConsole::TakePicture(std::filesystem::absolute("stuck.png"));
				}
				return frame < LongestWay + PictureTime;
			}
			arrived = frame;
			std::printf("way %u: %s\narrived at frame %u\n", frame, times.Second().c_str(), frame);
			WholeConsole::TakePicture(std::filesystem::absolute("arrived.png"));
			if (records)
				EXPECT_TRUE(AVPE::ClipRecorder::Process().Start());
			return true;
		}
		const u32 here = frame - arrived;
		if (here % 60 == 0)
		{
			std::printf("frame %u: %s%s, cycle %llu, memory %016llx\n", here, times.Second().c_str(), run.on_graphics_card ? CardWork().c_str() : "",
				static_cast<unsigned long long>(cpuRegs.cycle), static_cast<unsigned long long>(Checksum(eeMem->Main, Ps2MemSize::MainRam)));
			std::fflush(stdout);
		}
		if (battles && here % BattleEvery == 1)
			AVPE::GameCommands::LookAt("battle");
		if (here % 600 == 300)
			WholeConsole::TakePicture(std::filesystem::absolute("frame" + std::to_string(here) + ".png"));
		return here < frames;
	};
	EXPECT_EQ(WholeConsole::Play(run), "");
	if (records)
	{
		std::string error;
		EXPECT_TRUE(lucent::clip::write_avi(AVPE::ClipRecorder::Process().Kept(), AVPE::ClipRecorder::Rate, "last-seconds.avi", error)) << error;
	}
#ifdef __APPLE__
	TestWindow::Close();
#endif
}
