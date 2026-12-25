// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

#include "WholeConsole.h"

#include "StubHost.h"
#include "TestWindow.h"

#include "pcsx2/AVPE/Firmware.h"
#include "pcsx2/AVPE/PlayerSettings.h"
#include "pcsx2/AVPE/WorldTextures.h"
#include "pcsx2/CDVD/CDVDcommon.h"
#include "pcsx2/Config.h"
#include "pcsx2/GS/GS.h"
#include "pcsx2/Host.h"
#include "pcsx2/ImGui/ImGuiManager.h"
#include "pcsx2/MTGS.h"
#include "pcsx2/SIO/Pad/Pad.h"
#include "pcsx2/VMManager.h"

#include "common/Console.h"
#include "common/Error.h"
#include "common/FileSystem.h"
#include "common/MemorySettingsInterface.h"
#include "common/Path.h"

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#endif

#include <atomic>
#include <cstdlib>
#include <mutex>
#include <thread>

namespace
{
	const WholeConsole::Run* s_run;
	u32 s_frame;
	std::mutex s_said_mutex;
	std::string s_said;

	void Listen(LOGLEVEL, ConsoleColors, const std::string_view message)
	{
		const std::lock_guard lock(s_said_mutex);
		s_said.append(message).append("\n");
	}

	void Choose(MemorySettingsInterface& settings, const std::string& resources, const WholeConsole::Run& run)
	{
		EmuFolders::SetAppRoot();
		EmuFolders::Resources = resources;
		EmuFolders::DataRoot = run.folder.string();

		ImGuiManager::FontInfo font{};
		font.data = FileSystem::MapBinaryFileForRead(Path::Combine(resources, "fonts/Roboto-Regular.ttf").c_str());
		ImGuiManager::SetFonts({font});

		Host::Internal::SetBaseSettingsLayer(&settings);
		VMManager::SetDefaultSettings(settings, true, true, true, true, true);
		// On Linux the software renderer would show its picture through OpenGL, which wants a window.
#ifdef __APPLE__
		const char* const chosen = std::getenv("AVPE_TEST_RENDERER");
		const GSRendererType renderer = chosen && std::string_view(chosen) == "metal" ? GSRendererType::Metal : GSRendererType::VK;
#else
		constexpr GSRendererType renderer = GSRendererType::VK;
#endif
		settings.SetIntValue("EmuCore/GS", "Renderer", static_cast<int>(renderer));
		settings.SetBoolValue("EmuCore/GS", "VsyncEnable", false);
		settings.SetIntValue("EmuCore/GS", "ScreenshotFormat", static_cast<int>(GSScreenshotFormat::PNG));
		settings.SetFloatValue("Framerate", "NominalScalar", run.speed);
		settings.SetFloatValue("EmuCore/GS", "upscale_multiplier", run.scale);
		settings.SetStringValue("SPU2/Output", "Backend", "Null");
		settings.SetBoolValue("SPU2/Output", "OutputMuted", true);
		settings.SetBoolValue("InputSources", "SDL", false);
		settings.SetBoolValue("InputSources", "XInput", false);
		Pad::ClearPortBindings(settings, 0);
		settings.ClearSection("Hotkeys");
		settings.SetBoolValue("MemoryCards", "Slot1_Enable", false);
		settings.SetBoolValue("MemoryCards", "Slot2_Enable", false);
		settings.SetBoolValue("Logging", "EnableSystemConsole", true);
		settings.SetBoolValue("Logging", "EnableEEConsole", true);
		settings.SetBoolValue("Logging", "EnableIOPConsole", true);
		if (run.as_the_player_has_it)
		{
			// As the program's own Settings.cpp puts them for a player who chose nothing.
			using AVPE::PlayerSetting;
			using AVPE::PlayerSettings;
			settings.SetIntValue("EmuCore/GS", "MaxAnisotropy", 1 << PlayerSettings::Default(PlayerSetting::TextureFilter));
			settings.SetBoolValue("EmuCore/GS", "fxaa", PlayerSettings::Default(PlayerSetting::SmoothEdges) != 0);
			settings.SetIntValue("EmuCore/GS", "OsdMessagesPos", static_cast<int>(OsdOverlayPos::None));
			settings.SetBoolValue("EmuCore/GS", "OsdShowIndicators", false);
			AVPE::WorldTextures::Process().Use((run.folder / "world-textures").string(), Path::Combine(resources, "avpe/picture-network.dat"));
			AVPE::WorldTextures::Process().TurnOn(true);
		}
		VMManager::Internal::LoadStartupSettings();
	}

	std::string PlayHere(const WholeConsole::Run& run)
	{
		std::filesystem::create_directories(run.folder);
		Log::SetHostOutputLevel(LOGLEVEL_INFO, &Listen);
		static MemorySettingsInterface settings;
		const std::string resources = WholeConsole::Resources();
		Choose(settings, resources, run);
		AVPE::Firmware::Use(Path::Combine(resources, AVPE::Firmware::BuiltIn), (run.folder / "console.bin").string());
		if (!VMManager::Internal::CPUThreadInitialize())
			return "no memory for the console";

		VMManager::ApplySettings();
		if (run.prepare)
			run.prepare();
		VMBootParameters parameters;
		parameters.filename = run.disc;
		parameters.source_type = run.disc.empty() ? CDVD_SourceType::NoDisc : CDVD_SourceType::Iso;
		Error error;
		const bool started = VMManager::Initialize(parameters, &error) == VMBootResult::StartupSuccess;
		if (started)
		{
			if (!run.on_graphics_card)
				MTGS::SetSoftwareRendering(true, GSInterlaceMode::Automatic, false);
			s_run = &run;
			s_frame = 0;
			StubHost::cpu_thread = std::this_thread::get_id();
			StubHost::on_frame = [] {
				if (!s_run->on_frame(++s_frame))
					VMManager::SetState(VMState::Stopping);
			};
			VMManager::SetState(VMState::Running);
			while (VMManager::GetState() == VMState::Running)
				VMManager::Execute();
			if (run.at_end)
				run.at_end();
			StubHost::on_frame = nullptr;
			VMManager::Shutdown(false);
		}
		AVPE::WorldTextures::Process().Stop();
		VMManager::Internal::CPUThreadShutdown();
		Log::SetHostOutputLevel(LOGLEVEL_NONE, nullptr);
		return started ? std::string() : "no start: " + error.GetDescription();
	}
} // namespace

const char* WholeConsole::Resources()
{
	return std::getenv("AVPE_TEST_RESOURCES");
}

std::string WholeConsole::Play(const Run& run)
{
	// The console has a thread of its own, as in the program: a Mac opens the graphics on the first one.
	std::string failure;
	std::atomic_bool done = false;
	std::thread console([&] {
		failure = PlayHere(run);
		done = true;
	});
#ifdef __APPLE__
	while (!done)
	{
		if (TestWindow::Get())
			TestWindow::Pump(0.05);
		else
			CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.05, false);
	}
#endif
	console.join();
	return failure;
}

bool WholeConsole::Said(const std::string_view words)
{
	const std::lock_guard lock(s_said_mutex);
	return s_said.find(words) != std::string::npos;
}

void WholeConsole::TakePicture(const std::filesystem::path& file)
{
	MTGS::RunOnGSThread([path = file.string()] { GSQueueSnapshot(path); });
}
