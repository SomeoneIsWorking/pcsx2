// The port's settings on top of the PCSX2 core's.
#include "pcsx2-cvs2/Settings.h"

#include "pcsx2-avpe/RenderScale.h"

#include "pcsx2/AVPE/Firmware.h"
#include "pcsx2/AVPE/PlayerDataFolder.h"
#include "pcsx2/Config.h"
#include "pcsx2/Host.h"
#include "pcsx2/INISettingsInterface.h"
#include "pcsx2/ImGui/ImGuiManager.h"
#include "pcsx2/VMManager.h"

#include "common/Error.h"
#include "common/FileSystem.h"
#include "common/Path.h"

#include <lucent/log.h>

#include <memory>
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
		// PCSX2's own messages and icons never cover the game.
		s_base->SetIntValue("EmuCore/GS", "OsdMessagesPos", static_cast<int>(OsdOverlayPos::None));
		s_base->SetBoolValue("EmuCore/GS", "OsdShowIndicators", false);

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
		return true;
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
		const float scale = static_cast<float>(AVPE::RenderScale::ForSurface(surface_width, surface_height));
		if (Host::GetBaseFloatSettingValue("EmuCore/GS", "upscale_multiplier", 1.0f) == scale)
			return;
		Host::SetBaseFloatSettingValue("EmuCore/GS", "upscale_multiplier", scale);
		Save();
		lucent::info("cvs2-settings", "drawing at {} times the original resolution", scale);
		if (VMManager::HasValidVM())
			VMManager::ApplySettings();
	}

	void Shutdown()
	{
		Save();
	}
} // namespace CVS2::Settings
