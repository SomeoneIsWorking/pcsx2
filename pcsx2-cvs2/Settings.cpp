// The port's settings on top of the PCSX2 core's.
#include "pcsx2-cvs2/Settings.h"

#include "pcsx2-avpe/RenderScale.h"

#include "pcsx2/AVPE/Firmware.h"
#include "pcsx2/AVPE/PlayerDataFolder.h"
#include "pcsx2/CVS2/GameIdentity.h"
#include "pcsx2/CVS2/SaveCard.h"
#include "pcsx2/CVS2/WideFrame.h"
#include "pcsx2/Config.h"
#include "pcsx2/GS/Renderers/Common/GSDevice.h"
#include "pcsx2/Host.h"
#include "pcsx2/INISettingsInterface.h"
#include "pcsx2/ImGui/ImGuiManager.h"
#include "pcsx2/Input/InputManager.h"
#include "pcsx2/SIO/Pad/Pad.h"
#include "pcsx2/VMManager.h"

#include "common/Error.h"
#include "common/FileSystem.h"
#include "common/Path.h"

#include "finer/Rule.h"

#include <fmt/format.h>
#include <lucent/log.h>

#include <memory>
#include <numeric>
#include <span>

namespace CVS2::Settings
{
	static std::unique_ptr<INISettingsInterface> s_base;
	static std::unique_ptr<INISettingsInterface> s_secrets;

	static bool InitializeFonts()
	{
		const std::string path = EmuFolders::GetOverridableResourcePath("fonts" FS_OSPATH_SEPARATOR_STR "Roboto-Regular.ttf");
		const std::span<const u8> data = FileSystem::MapBinaryFileForRead(path.c_str());
		if (data.empty())
		{
			lucent::error("cvs2-settings", "could not load bundled text font: {}", path);
			return false;
		}
		ImGuiManager::SetFonts({ImGuiManager::FontInfo{.data = data, .exclude_ranges = {}, .face_name = nullptr, .is_emoji_font = false}});
		return true;
	}

	static bool PrepareFolders(const std::string& data_path)
	{
		Error error;
		if (data_path.empty())
		{
			lucent::error("cvs2-settings", "this system names no folder for the player's data");
			return false;
		}
		if (!FileSystem::EnsureDirectoryExists(data_path.c_str(), true, &error))
		{
			lucent::error("cvs2-settings", "could not create data root: {}", error.GetDescription());
			return false;
		}
		EmuConfig.CustomDataPath = data_path;
		EmuFolders::SetAppRoot();
		if (!EmuFolders::SetResourcesDirectory())
		{
			lucent::error("cvs2-settings", "the program's resources are missing beside it");
			return false;
		}
		if (!EmuFolders::SetDataDirectory(&error))
		{
			lucent::error("cvs2-settings", "could not create data directory: {}", error.GetDescription());
			return false;
		}
		return true;
	}

	static constexpr const char* FullscreenKey = "StartFullscreen";

	// The game's own setup is Square, Triangle, R1 punch and Cross, Circle, R2 kick, light to hard; L1 and L2 are all three at once.
	static const InputManager::GenericInputBindingMapping KEYS = {
		{GenericInputBinding::DPadUp, "Keyboard/Up"},
		{GenericInputBinding::DPadDown, "Keyboard/Down"},
		{GenericInputBinding::DPadLeft, "Keyboard/Left"},
		{GenericInputBinding::DPadRight, "Keyboard/Right"},
		{GenericInputBinding::Square, "Keyboard/A"},
		{GenericInputBinding::Triangle, "Keyboard/S"},
		{GenericInputBinding::R1, "Keyboard/D"},
		{GenericInputBinding::Cross, "Keyboard/Z"},
		{GenericInputBinding::Circle, "Keyboard/X"},
		{GenericInputBinding::R2, "Keyboard/C"},
		{GenericInputBinding::L1, "Keyboard/F"},
		{GenericInputBinding::L2, "Keyboard/V"},
		{GenericInputBinding::Start, "Keyboard/Return"},
		{GenericInputBinding::Select, "Keyboard/Space"},
	};

	// What a player cannot choose, whatever the file says.
	static void SetFixed(SettingsInterface& settings)
	{
		// PCSX2's own messages and icons never cover the game.
		settings.SetIntValue("EmuCore/GS", "OsdMessagesPos", static_cast<int>(OsdOverlayPos::None));
		settings.SetBoolValue("EmuCore/GS", "OsdShowIndicators", false);
		// The keyboard alone: controllers are added as they are connected. It leaves out PCSX2's hotkeys (saved states, speed, pause).
		Pad::SetDefaultControllerConfig(settings);
		Pad::ClearPortBindings(settings, 0);
		Pad::MapController(settings, 0, KEYS);
		// The game draws every field whole, a half line lower each second time, so each is shown as it is and none is mixed.
		settings.SetIntValue("EmuCore/GS", "deinterlace_mode", static_cast<int>(GSInterlaceMode::BobBFF));
		settings.SetIntValue("EmuCore/GS", "TVShader", static_cast<int>(PresentShader::EVEN_PIXELS));
		// One card; the game looks for its save on both.
		settings.SetBoolValue("MemoryCards", "Slot1_Enable", true);
		settings.SetStringValue("MemoryCards", "Slot1_Filename", SaveCard::FileName);
		settings.SetBoolValue("MemoryCards", "Slot2_Enable", false);
		if (!settings.ContainsValue("UI", FullscreenKey))
			settings.SetBoolValue("UI", FullscreenKey, true);
	}

	bool Initialize(const std::string& data_path, const std::string& bios)
	{
		if (!PrepareFolders(Path::ToNativePath(data_path.empty() ? AVPE::PlayerDataFolder::Find() : data_path)) || !InitializeFonts())
			return false;

		Error error;
		const std::string base_path = Path::Combine(EmuFolders::Settings, "PCSX2.ini");
		const bool base_exists = FileSystem::FileExists(base_path.c_str());
		s_base = std::make_unique<INISettingsInterface>(base_path);
		Host::Internal::SetBaseSettingsLayer(s_base.get());
		if (!base_exists || !s_base->Load() || !VMManager::Internal::CheckSettingsVersion())
		{
			VMManager::SetDefaultSettings(*s_base, true, true, true, true, true);
			if (!s_base->Save(&error))
			{
				lucent::error("cvs2-settings", "could not save settings: {}", error.GetDescription());
				return false;
			}
		}
		SetFixed(*s_base);

		const std::string secrets_path = Path::Combine(EmuFolders::Settings, "secrets.ini");
		s_secrets = std::make_unique<INISettingsInterface>(secrets_path);
		Host::Internal::SetSecretsSettingsLayer(s_secrets.get());
		if ((!FileSystem::FileExists(secrets_path.c_str()) || !s_secrets->Load()) && !s_secrets->Save(&error))
		{
			lucent::error("cvs2-settings", "could not save secrets: {}", error.GetDescription());
			return false;
		}

		AVPE::Firmware::Use(bios.empty() ? Path::Combine(EmuFolders::Resources, AVPE::Firmware::BuiltIn) : bios,
			Path::Combine(EmuFolders::DataRoot, bios.empty() ? "console.bin" : Path::Combine("bios", Path::GetFileName(bios))));
		VMManager::Internal::LoadStartupSettings();
		return SaveCard::Prepare();
	}

	std::string CacheFolder(const std::string& data_path)
	{
		const std::string all = data_path.empty() ? AVPE::PlayerDataFolder::FindCache() : Path::Combine(EmuFolders::DataRoot, "cache");
		return Path::Combine(all, fmt::format("{}-{:08x}", GameIdentity::Serial, GameIdentity::ProgramSum));
	}

	void Save()
	{
		if (!s_base || !s_base->IsDirty())
			return;
		Error error;
		if (!s_base->Save(&error))
			lucent::error("cvs2-settings", "could not save settings: {}", error.GetDescription());
	}

	void FitResolution(const u32 surface_width, const u32 surface_height)
	{
		WideFrame::FitSurface(surface_width, surface_height);
		// Whole pixels for each of a finer picture's, in the half-line shift of every second field too.
		const u32 step = std::lcm(2u, static_cast<u32>(cvs2::finer::Scale));
		const float scale = static_cast<float>(AVPE::RenderScale::ForSurface(surface_width, surface_height, step));
		if (Host::GetBaseFloatSettingValue("EmuCore/GS", "upscale_multiplier", 1.0f) == scale)
			return;
		Host::SetBaseFloatSettingValue("EmuCore/GS", "upscale_multiplier", scale);
		Save();
		lucent::info("cvs2-settings", "drawing at {} times the original resolution", scale);
		if (VMManager::HasValidVM())
			VMManager::ApplySettings();
	}

	void KeepFullscreen(const bool fullscreen)
	{
		Host::SetBaseBoolSettingValue("UI", FullscreenKey, fullscreen);
		Save();
	}

	void Shutdown()
	{
		Save();
	}
} // namespace CVS2::Settings
