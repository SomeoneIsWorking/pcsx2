// AVPE-owned persistence setup for the PCSX2 core.
#include "pcsx2-avpe/Settings.h"

#include "pcsx2-avpe/RenderScale.h"

#include "pcsx2/AVPE/KeyBindings.h"
#include "pcsx2/AVPE/NativeSaveCalls.h"
#include "pcsx2/AVPE/NativeSaveImport.h"
#include "pcsx2/Config.h"
#include "pcsx2/Host.h"
#include "pcsx2/ImGui/ImGuiManager.h"
#include "pcsx2/INISettingsInterface.h"
#include "pcsx2/VMManager.h"

#include "common/Error.h"
#include "common/FileSystem.h"
#include "common/Path.h"

#include <lucent/log.h>

#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace AVPE::Settings
{
	static std::unique_ptr<INISettingsInterface> s_base;
	static std::unique_ptr<INISettingsInterface> s_secrets;

	static bool InitializeFonts()
	{
		const std::string path =
			EmuFolders::GetOverridableResourcePath("fonts" FS_OSPATH_SEPARATOR_STR "Roboto-Regular.ttf");
		const std::span<const u8> data = FileSystem::MapBinaryFileForRead(path.c_str());
		if (data.empty())
		{
			lucent::error("avpe-settings", "could not load bundled text font: {}", path);
			return false;
		}

		ImGuiManager::SetFonts({ImGuiManager::FontInfo{
			.data = data,
			.exclude_ranges = {},
			.face_name = nullptr,
			.is_emoji_font = false,
		}});
		return true;
	}

	static constexpr const char* KeysSection = "AVPE/Keys";

	static void LoadKeys()
	{
		KeyBindings& keys = KeyBindings::Process();
		keys.Load([](const std::string_view name, const u32 fallback) {
			return static_cast<u32>(Host::GetBaseUIntSettingValue(KeysSection, std::string(name).c_str(), fallback));
		});
		keys.OnChange([&keys] {
			for (size_t index = 0; index < KeyBindings::Count; index++)
			{
				const GameKey action = static_cast<GameKey>(index);
				Host::SetBaseUIntSettingValue(KeysSection, std::string(KeyBindings::NameOf(action)).c_str(), keys.KeyOf(action));
			}
			Save();
		});
	}

	bool Initialize(const std::string& data_path)
	{
		Error error;
		if (!data_path.empty() && !FileSystem::EnsureDirectoryExists(data_path.c_str(), true, &error))
		{
			lucent::error("avpe-settings", "could not create data root: {}", error.GetDescription());
			return false;
		}
		EmuConfig.CustomDataPath = data_path;
		EmuFolders::SetAppRoot();
		if (!EmuFolders::SetResourcesDirectory())
		{
			lucent::error("avpe-settings", "PCSX2 core resources are missing beside the AVPE executable");
			return false;
		}
		if (!InitializeFonts())
			return false;

		if (!EmuFolders::SetDataDirectory(&error))
		{
			lucent::error("avpe-settings", "could not create data directory: {}", error.GetDescription());
			return false;
		}

		const std::string base_path = Path::Combine(EmuFolders::Settings, "PCSX2.ini");
		const bool base_exists = FileSystem::FileExists(base_path.c_str());
		s_base = std::make_unique<INISettingsInterface>(base_path);
		Host::Internal::SetBaseSettingsLayer(s_base.get());
		if (!base_exists || !s_base->Load() || !VMManager::Internal::CheckSettingsVersion())
		{
			VMManager::SetDefaultSettings(*s_base, true, true, true, true, true);
			if (!s_base->Save(&error))
			{
				lucent::error("avpe-settings", "could not save settings: {}", error.GetDescription());
				return false;
			}
		}

		// PCSX2's own messages and icons never cover the game.
		s_base->SetIntValue("EmuCore/GS", "OsdMessagesPos", static_cast<int>(OsdOverlayPos::None));
		s_base->SetBoolValue("EmuCore/GS", "OsdShowIndicators", false);

		const std::string secrets_path = Path::Combine(EmuFolders::Settings, "secrets.ini");
		s_secrets = std::make_unique<INISettingsInterface>(secrets_path);
		Host::Internal::SetSecretsSettingsLayer(s_secrets.get());
		if (!FileSystem::FileExists(secrets_path.c_str()) || !s_secrets->Load())
		{
			if (!s_secrets->Save(&error))
			{
				lucent::error("avpe-settings", "could not save secrets: {}", error.GetDescription());
				return false;
			}
		}

		LoadKeys();
		VMManager::Internal::LoadStartupSettings();
		return true;
	}

	void Save()
	{
		if (!s_base || !s_base->IsDirty())
			return;
		Error error;
		if (!s_base->Save(&error))
			lucent::error("avpe-settings", "could not save settings: {}", error.GetDescription());
	}

	bool StartsFullscreen()
	{
		return Host::GetBaseBoolSettingValue("UI", "StartFullscreen", true);
	}

	void SetStartsFullscreen(const bool fullscreen)
	{
		Host::SetBaseBoolSettingValue("UI", "StartFullscreen", fullscreen);
		Save();
	}

	void FitResolution(const u32 surface_height)
	{
		const float scale = static_cast<float>(RenderScale::ForSurfaceHeight(surface_height));
		if (Host::GetBaseFloatSettingValue("EmuCore/GS", "upscale_multiplier", 1.0f) == scale)
			return;
		Host::SetBaseFloatSettingValue("EmuCore/GS", "upscale_multiplier", scale);
		Save();
		lucent::info("avpe-settings", "drawing at {} times the original resolution", scale);
		if (VMManager::HasValidVM())
			VMManager::ApplySettings();
	}

	namespace
	{
		// The saves folder, with what an earlier version kept on its memory card.
		std::string SavesFolder()
		{
			const std::string folder = Path::Combine(EmuFolders::DataRoot, "saves");
			NativeSaveImport::ImportOnce(Path::Combine(EmuFolders::MemoryCards,
											 Host::GetBaseStringSettingValue("MemoryCards", "Slot1_Filename", "Mcd001.ps2")),
				folder);
			return folder;
		}
	} // namespace

	bool ImportCard(const std::string& card)
	{
		return NativeSaveImport::ImportCard(card, SavesFolder());
	}

	void PrepareSaves()
	{
		NativeSaveCalls::Process().Use(SavesFolder());
		// Nothing plugs a card in any more.
		Host::SetBaseBoolSettingValue("MemoryCards", "Slot1_Enable", false);
		Host::SetBaseBoolSettingValue("MemoryCards", "Slot2_Enable", false);
	}

	void Shutdown()
	{
		Save();
	}
} // namespace AVPE::Settings
