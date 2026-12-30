// AVPE-owned persistence setup for the PCSX2 core.
#include "pcsx2-avpe/Settings.h"

#include "pcsx2-avpe/EmulationThread.h"
#include "pcsx2-avpe/RenderScale.h"
#include "pcsx2-avpe/Runtime.h"

#include "pcsx2/AVPE/CameraScroll.h"
#include "pcsx2/AVPE/ClipRecorder.h"
#include "pcsx2/AVPE/DecorFog.h"
#include "pcsx2/AVPE/FinishedPicture.h"
#include "pcsx2/AVPE/Firmware.h"
#include "pcsx2/AVPE/FramePace.h"
#include "pcsx2/AVPE/KeyBindings.h"
#include "pcsx2/AVPE/NativeSaveCalls.h"
#include "pcsx2/AVPE/NativeSaveImport.h"
#include "pcsx2/AVPE/PlayerDataFolder.h"
#include "pcsx2/AVPE/PlayerSettings.h"
#include "pcsx2/AVPE/QuickSave.h"
#include "pcsx2/AVPE/WorldLight.h"
#include "pcsx2/AVPE/WorldTextures.h"
#include "pcsx2/Config.h"
#include "pcsx2/Host.h"
#include "pcsx2/ImGui/ImGuiManager.h"
#include "pcsx2/INISettingsInterface.h"
#include "pcsx2/VMManager.h"

#include "common/Error.h"
#include "common/FileSystem.h"
#include "common/Path.h"

#include <lucent/log.h>

#include <algorithm>
#include <bit>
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

	static constexpr const char* PlayerSection = "AVPE/Settings";
	static constexpr const char* DrawingSection = "EmuCore/GS";
	// Emulation thread.
	static u32 s_surface_width = 0;
	static u32 s_surface_height = 0;

	static u32 ReadPlayerSetting(const PlayerSetting setting, const u32 fallback)
	{
		switch (setting)
		{
			case PlayerSetting::FullScreen:
				return Host::GetBaseBoolSettingValue("UI", "StartFullscreen", fallback != 0) ? 1 : 0;
			case PlayerSetting::Resolution:
				return Host::GetBaseUIntSettingValue(PlayerSection, "Resolution", fallback);
			case PlayerSetting::Look:
				return Host::GetBaseUIntSettingValue(PlayerSection, "Look", fallback);
			case PlayerSetting::FinerTextures:
				return Host::GetBaseUIntSettingValue(PlayerSection, "FinerTextures", fallback);
			case PlayerSetting::Light:
				return Host::GetBaseUIntSettingValue(PlayerSection, "Light", fallback);
			case PlayerSetting::SoftMist:
				return Host::GetBaseUIntSettingValue(PlayerSection, "SoftMist", fallback);
			case PlayerSetting::TextureFilter:
			{
				// 0.1.0 kept a choice only with the core's own settings, where 0 was also what nobody had chosen.
				const int kept = std::max(Host::GetBaseIntSettingValue(DrawingSection, "MaxAnisotropy", 0), 0);
				return Host::GetBaseUIntSettingValue(PlayerSection, "TextureFilter", kept > 1 ? static_cast<u32>(std::bit_width(static_cast<u32>(kept)) - 1) : fallback);
			}
			case PlayerSetting::SmoothEdges:
				return Host::GetBaseUIntSettingValue(PlayerSection, "SmoothEdges", fallback);
			case PlayerSetting::VerticalSync:
				return Host::GetBaseBoolSettingValue(DrawingSection, "VsyncEnable", fallback != 0) ? 1 : 0;
			case PlayerSetting::FrameRate:
				return Host::GetBaseUIntSettingValue(PlayerSection, "FrameRate", fallback);
			case PlayerSetting::Autosaves:
				return Host::GetBaseBoolSettingValue(PlayerSection, "Autosaves", fallback != 0) ? 1 : 0;
			case PlayerSetting::ScrollSpeed:
				return Host::GetBaseUIntSettingValue(PlayerSection, "ScrollSpeed", fallback);
			case PlayerSetting::KeepSeconds:
				return Host::GetBaseBoolSettingValue(PlayerSection, "KeepSeconds", fallback != 0) ? 1 : 0;
		}
		return fallback;
	}

	// What the choices for the look of the world come to.
	static void ApplyLook()
	{
		const PlayerSettings& settings = PlayerSettings::Process();
		const u32 filter = settings.InForce(PlayerSetting::TextureFilter);
		Host::SetBaseIntSettingValue(DrawingSection, "MaxAnisotropy", filter == 0 ? 0 : 1 << filter);
		Host::SetBaseBoolSettingValue(DrawingSection, "fxaa", settings.InForce(PlayerSetting::SmoothEdges) != 0);
		DecorFog::Process().TurnOn(settings.IsOn(PlayerSetting::Look));
		WorldTextures::Process().TurnOn(settings.InForce(PlayerSetting::FinerTextures) != 0);
		WorldLight::Process().TurnOn(settings.InForce(PlayerSetting::Light) != 0, settings.InForce(PlayerSetting::SoftMist) != 0);
	}

	static void ApplyKeepSeconds()
	{
		PlayerSettings::Process().IsOn(PlayerSetting::KeepSeconds) ? static_cast<void>(ClipRecorder::Process().Start()) : ClipRecorder::Process().Stop();
	}

	// Emulation thread.
	static void ApplyPlayerSetting(const PlayerSetting setting)
	{
		const u32 value = PlayerSettings::Process().ValueOf(setting);
		switch (setting)
		{
			case PlayerSetting::FullScreen:
				Host::SetBaseBoolSettingValue("UI", "StartFullscreen", value != 0);
				Runtime::Get()->SetFullscreen(value != 0);
				break;
			case PlayerSetting::Resolution:
				Host::SetBaseUIntSettingValue(PlayerSection, "Resolution", value);
				FitResolution(s_surface_width, s_surface_height);
				break;
			case PlayerSetting::Look:
				Host::SetBaseUIntSettingValue(PlayerSection, "Look", value);
				ApplyLook();
				break;
			case PlayerSetting::FinerTextures:
				Host::SetBaseUIntSettingValue(PlayerSection, "FinerTextures", value);
				ApplyLook();
				break;
			case PlayerSetting::Light:
				Host::SetBaseUIntSettingValue(PlayerSection, "Light", value);
				ApplyLook();
				break;
			case PlayerSetting::SoftMist:
				Host::SetBaseUIntSettingValue(PlayerSection, "SoftMist", value);
				ApplyLook();
				break;
			case PlayerSetting::TextureFilter:
				Host::SetBaseUIntSettingValue(PlayerSection, "TextureFilter", value);
				ApplyLook();
				break;
			case PlayerSetting::SmoothEdges:
				Host::SetBaseUIntSettingValue(PlayerSection, "SmoothEdges", value);
				ApplyLook();
				break;
			case PlayerSetting::VerticalSync:
				Host::SetBaseBoolSettingValue(DrawingSection, "VsyncEnable", value != 0);
				break;
			case PlayerSetting::FrameRate:
				Host::SetBaseUIntSettingValue(PlayerSection, "FrameRate", value);
				FramePace::Process().RunAtSixty(value != 0);
				break;
			case PlayerSetting::Autosaves:
				Host::SetBaseBoolSettingValue(PlayerSection, "Autosaves", value != 0);
				QuickSave::Process().EnableAutosaves(value != 0);
				break;
			case PlayerSetting::ScrollSpeed:
				Host::SetBaseUIntSettingValue(PlayerSection, "ScrollSpeed", value);
				CameraScroll::Process().SetPace(PlayerSettings::ScrollPace(value));
				break;
			case PlayerSetting::KeepSeconds:
				Host::SetBaseBoolSettingValue(PlayerSection, "KeepSeconds", value != 0);
				ApplyKeepSeconds();
				break;
		}
		Save();
		const bool draws = setting == PlayerSetting::Look || PlayerSettings::BelongsToLook(setting) || setting == PlayerSetting::VerticalSync;
		if (draws && VMManager::HasValidVM())
			VMManager::ApplySettings();
	}

	static void LoadPlayerSettings()
	{
		PlayerSettings& settings = PlayerSettings::Process();
		settings.Load(ReadPlayerSetting);
		WorldTextures::Process().Use(Path::Combine(EmuFolders::DataRoot, "world-textures"), Path::Combine(EmuFolders::Resources, "avpe/picture-network.dat"));
		ApplyLook();
		QuickSave::Process().EnableAutosaves(settings.IsOn(PlayerSetting::Autosaves));
		FramePace::Process().RunAtSixty(settings.IsOn(PlayerSetting::FrameRate));
		CameraScroll::Process().SetPace(PlayerSettings::ScrollPace(settings.ValueOf(PlayerSetting::ScrollSpeed)));
		// For the picture in a report too, which is taken without the recording.
		FinishedPicture::Process().Allow();
		ApplyKeepSeconds();
		// Never in the middle of the guest's own code, where a controller's choice comes from.
		settings.OnChange([](const PlayerSetting setting) {
			Runtime::Get()->GetEmulationThread().Post([setting] { ApplyPlayerSetting(setting); });
		});
	}

	std::string Disc()
	{
		return Host::GetBaseStringSettingValue(PlayerSection, "Disc", "");
	}

	void KeepDisc(const std::string& path)
	{
		Host::SetBaseStringSettingValue(PlayerSection, "Disc", Path::RealPath(path).c_str());
		Save();
	}

	bool Initialize(const std::string& named_data_path, const std::string& bios)
	{
		Error error;
		const std::string data_path = Path::ToNativePath(named_data_path.empty() ? PlayerDataFolder::Find() : named_data_path);
		if (data_path.empty())
		{
			lucent::error("avpe-settings", "this system names no folder for the player's data");
			return false;
		}
		if (!FileSystem::EnsureDirectoryExists(data_path.c_str(), true, &error))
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

		Firmware::Use(bios.empty() ? Path::Combine(EmuFolders::Resources, Firmware::BuiltIn) : bios,
			Path::Combine(EmuFolders::DataRoot, bios.empty() ? "console.bin" : Path::Combine("bios", Path::GetFileName(bios))));

#ifdef _WIN32
		// Up to 0.4.1 Vulkan was not tried first. Nobody chose what is kept here: it is what worked when something else had failed.
		constexpr const char* VulkanFirst = "VulkanFirst";
		if (!Host::GetBaseBoolSettingValue(PlayerSection, VulkanFirst, false))
		{
			Host::SetBaseBoolSettingValue(PlayerSection, VulkanFirst, true);
			Host::SetBaseIntSettingValue(DrawingSection, "Renderer", static_cast<int>(GSRendererType::Auto));
		}
#endif

		LoadKeys();
		LoadPlayerSettings();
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

	void FitResolution(const u32 surface_width, const u32 surface_height)
	{
		s_surface_width = surface_width;
		s_surface_height = surface_height;
		const u32 chosen = PlayerSettings::Process().ValueOf(PlayerSetting::Resolution);
		const float scale = static_cast<float>(chosen != 0 ? chosen : RenderScale::ForSurface(surface_width, surface_height));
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
		WorldTextures::Process().Stop();
		Save();
	}
} // namespace AVPE::Settings
