// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

// The whole console starts this port's own ROM, without a disc, up to its picture: both processors on their
// recompilers, the interrupts, the calls between the two processors, the transfers and the software renderer.
//
// It needs a graphics driver and a folder with PCSX2's resources and firmware/OpenPS2BIOS.bin in it, named by
// AVPE_TEST_RESOURCES, and a process of its own.

#include "StubHost.h"

#include "pcsx2/AVPE/Firmware.h"
#include "pcsx2/CDVD/CDVDcommon.h"
#include "pcsx2/Config.h"
#include "pcsx2/GS/GS.h"
#include "pcsx2/GS/Renderers/Common/GSRenderer.h"
#include "pcsx2/Host.h"
#include "pcsx2/ImGui/ImGuiManager.h"
#include "pcsx2/MTGS.h"
#include "pcsx2/R5900.h"
#include "pcsx2/SIO/Pad/Pad.h"
#include "pcsx2/VMManager.h"

#include "common/Console.h"
#include "common/Error.h"
#include "common/FileSystem.h"
#include "common/MemorySettingsInterface.h"
#include "common/Path.h"

#include <gtest/gtest.h>

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#endif

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <set>
#include <string>
#include <thread>

namespace
{
	constexpr u32 Frames = 600;

	u32 s_frame;
	std::string s_picture;
	std::mutex s_said_mutex;
	std::string s_said;

	void Listen(LOGLEVEL, ConsoleColors, const std::string_view message)
	{
		const std::lock_guard lock(s_said_mutex);
		s_said.append(message).append("\n");
	}

	bool Said(const std::string_view words)
	{
		const std::lock_guard lock(s_said_mutex);
		return s_said.find(words) != std::string::npos;
	}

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

	void Choose(MemorySettingsInterface& settings, const std::string& resources, const std::string& scratch)
	{
		EmuFolders::SetAppRoot();
		EmuFolders::Resources = resources;
		EmuFolders::DataRoot = scratch;

		ImGuiManager::FontInfo font{};
		font.data = FileSystem::MapBinaryFileForRead(Path::Combine(resources, "fonts/Roboto-Regular.ttf").c_str());
		ImGuiManager::SetFonts({font});

		Host::Internal::SetBaseSettingsLayer(&settings);
		VMManager::SetDefaultSettings(settings, true, true, true, true, true);
		// On Linux the software renderer would show its picture through OpenGL, which wants a window.
#ifdef __APPLE__
		constexpr GSRendererType renderer = GSRendererType::Metal;
#else
		constexpr GSRendererType renderer = GSRendererType::VK;
#endif
		settings.SetIntValue("EmuCore/GS", "Renderer", static_cast<int>(renderer));
		settings.SetBoolValue("EmuCore/GS", "VsyncEnable", false);
		settings.SetIntValue("EmuCore/GS", "ScreenshotFormat", static_cast<int>(GSScreenshotFormat::PNG));
		settings.SetFloatValue("Framerate", "NominalScalar", 10.0f);
		settings.SetStringValue("SPU2/Output", "OutputModule", "nullout");
		settings.SetBoolValue("InputSources", "SDL", false);
		settings.SetBoolValue("InputSources", "XInput", false);
		Pad::ClearPortBindings(settings, 0);
		settings.ClearSection("Hotkeys");
		settings.SetBoolValue("MemoryCards", "Slot1_Enable", false);
		settings.SetBoolValue("MemoryCards", "Slot2_Enable", false);
		settings.SetBoolValue("Logging", "EnableSystemConsole", true);
		settings.SetBoolValue("Logging", "EnableEEConsole", true);
		settings.SetBoolValue("Logging", "EnableIOPConsole", true);
		VMManager::Internal::LoadStartupSettings();
	}

	void StartUpToThePicture(const std::string& resources)
	{
		const std::filesystem::path scratch = std::filesystem::absolute(AVPE_TEST_SCRATCH_ROOT) / "console-rom";
		std::filesystem::create_directories(scratch);
		s_picture = (scratch / "boot-screen.png").string();
		std::filesystem::remove(s_picture);

		Log::SetHostOutputLevel(LOGLEVEL_INFO, &Listen);
		static MemorySettingsInterface settings;
		Choose(settings, resources, scratch.string());
		AVPE::Firmware::Use(Path::Combine(resources, AVPE::Firmware::BuiltIn), (scratch / "console").string());

		ASSERT_TRUE(VMManager::Internal::CPUThreadInitialize());
		VMManager::ApplySettings();
		VMBootParameters parameters;
		parameters.source_type = CDVD_SourceType::NoDisc;
		Error error;
		const VMBootResult started = VMManager::Initialize(parameters, &error);
		size_t colours = 0;
		if (started == VMBootResult::StartupSuccess)
		{
			EXPECT_EQ(Cpu, &recCpu);
			MTGS::SetSoftwareRendering(true, GSInterlaceMode::Automatic, false);
			s_frame = 0;
			StubHost::on_frame = [] {
				if (++s_frame == Frames - 60)
					MTGS::RunOnGSThread([] { GSQueueSnapshot(s_picture); });
				if (s_frame == Frames)
					VMManager::SetState(VMState::Stopping);
			};
			VMManager::SetState(VMState::Running);
			while (VMManager::GetState() == VMState::Running)
				VMManager::Execute();
			colours = ColoursInPictureMemory();
			StubHost::on_frame = nullptr;
			VMManager::Shutdown(false);
		}
		VMManager::Internal::CPUThreadShutdown();
		Log::SetHostOutputLevel(LOGLEVEL_NONE, nullptr);

		ASSERT_EQ(started, VMBootResult::StartupSuccess) << error.GetDescription();
		EXPECT_TRUE(Said("[openbios:ee] OpenPS2BIOS"));
		EXPECT_TRUE(Said("[openbios:osd] drive")); // which the second processor tells it
		EXPECT_FALSE(Said("fatal"));
		EXPECT_FALSE(Said("unsupported"));
		EXPECT_GT(colours, 2u) << "nothing was drawn";
		EXPECT_TRUE(std::filesystem::exists(s_picture));
		std::printf("%zu colours\n", colours);
	}
} // namespace

TEST(ConsoleRom, StartsUpToItsPicture)
{
	const char* const resources = std::getenv("AVPE_TEST_RESOURCES");
	if (!resources)
		GTEST_SKIP() << "AVPE_TEST_RESOURCES names no folder";

	// The console has a thread of its own, as in the program: a Mac opens the graphics on the first one.
	std::atomic_bool done = false;
	std::thread console([&] {
		StartUpToThePicture(resources);
		done = true;
	});
#ifdef __APPLE__
	while (!done)
		CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, false);
#endif
	console.join();
}
