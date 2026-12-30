// What the player chooses on the game's settings page. Fork-local.

#include "AVPE/PlayerSettings.h"

namespace AVPE
{
	namespace
	{
		constexpr u32 MostTimesTheResolution = 8;
		// Sixteen times.
		constexpr u32 MostTextureFilter = 4;

		struct Info
		{
			std::string_view title;
			std::string_view advice;
			u32 fallback = 0;
			u32 choices = 2;
		};

		constexpr std::array ScrollPercents{50u, 75u, 100u, 150u, 200u};

		// By PlayerSetting.
		constexpr std::array<Info, PlayerSettings::Count> Infos{{
			{"Picture", "F11 changes this at any time.", 1},
			{"Drawing resolution", "Higher is sharper and asks more of the graphics card.", 0, MostTimesTheResolution + 1},
			{"Look of the world", "As on the PS2 sets the choices below it aside.", 1},
			{"Finer textures", "Made in the background the first time each is seen.", 1},
			{"Light and shade", "Shadows, soft shade, and light from lava, fire and shots.", 1},
			{"Soft mist", "Mist fades where it meets the ground instead of ending in a line.", 1},
			{"Texture filtering", "Keeps the ground sharp where it is seen from a low angle.", MostTextureFilter, MostTextureFilter + 1},
			{"Edge smoothing", "Softens jagged edges, and the whole picture a little.", 1},
			{"Vertical sync", "Waits for the screen, against tearing when the picture moves."},
			{"Frames a second", "The PS2 stopped at 30. 60 is smoother and asks more of the processor.", 1},
			{"Autosaves", "Saves after every five minutes of play and keeps the last three.", 1},
			{"Scroll speed", "Of the view, by the keys and at the edges of the screen.", 2, ScrollPercents.size()},
			{"Keep the last seconds", "For the report of a problem. In memory only until it is saved.", 1},
		}};

		const Info& InfoOf(const PlayerSetting setting)
		{
			return Infos[static_cast<size_t>(setting)];
		}
	} // namespace

	PlayerSettings::PlayerSettings()
	{
		for (size_t index = 0; index < Count; index++)
			m_values[index].store(Infos[index].fallback, std::memory_order_relaxed);
	}

	std::string_view PlayerSettings::Title(const PlayerSetting setting)
	{
		return InfoOf(setting).title;
	}

	std::string_view PlayerSettings::Advice(const PlayerSetting setting) const
	{
		return IsPossible(setting) ? InfoOf(setting).advice : "Needs Vulkan, which is not in use here. The log file says why.";
	}

	bool PlayerSettings::IsPossible(const PlayerSetting setting) const
	{
		return (setting != PlayerSetting::Light && setting != PlayerSetting::SoftMist && setting != PlayerSetting::KeepSeconds) || m_can_light.load(std::memory_order_relaxed);
	}

	std::string PlayerSettings::Shown(const PlayerSetting setting) const
	{
		return IsPossible(setting) ? Label(setting, ValueOf(setting)) : "Needs Vulkan";
	}

	u32 PlayerSettings::Default(const PlayerSetting setting)
	{
		return InfoOf(setting).fallback;
	}

	u32 PlayerSettings::Choices(const PlayerSetting setting)
	{
		return InfoOf(setting).choices;
	}

	std::string PlayerSettings::Label(const PlayerSetting setting, const u32 choice)
	{
		switch (setting)
		{
			case PlayerSetting::FullScreen:
				return choice != 0 ? "Full screen" : "Window";
			case PlayerSetting::Resolution:
				return choice == 0 ? "Auto" : choice == 1 ? "As on the PS2" :
				                                            std::to_string(choice) + " times the PS2's";
			case PlayerSetting::Look:
				return choice != 0 ? "Improved" : "As on the PS2";
			case PlayerSetting::FrameRate:
				return choice != 0 ? "60" : "30";
			case PlayerSetting::TextureFilter:
				return choice == 0 ? "Off" : std::to_string(1u << choice) + "x";
			case PlayerSetting::ScrollSpeed:
				return std::to_string(ScrollPercents[choice]) + "%";
			default:
				return choice != 0 ? "On" : "Off";
		}
	}

	float PlayerSettings::ScrollPace(const u32 choice)
	{
		return static_cast<float>(ScrollPercents[choice]) / 100.0f;
	}

	u32 PlayerSettings::InForce(const PlayerSetting setting) const
	{
		return BelongsToLook(setting) && !IsOn(PlayerSetting::Look) ? 0 : ValueOf(setting);
	}

	void PlayerSettings::Choose(const PlayerSetting setting, const u32 choice)
	{
		if (choice >= Choices(setting) || m_values[static_cast<size_t>(setting)].exchange(choice, std::memory_order_relaxed) == choice)
			return;
		if (m_apply)
			m_apply(setting);
	}

	void PlayerSettings::Turn(const PlayerSetting setting, const bool forward)
	{
		if (!IsPossible(setting))
			return;
		const u32 choices = Choices(setting);
		Choose(setting, (ValueOf(setting) + (forward ? 1 : choices - 1)) % choices);
	}

	void PlayerSettings::Reset()
	{
		for (size_t index = 0; index < Count; index++)
			Choose(static_cast<PlayerSetting>(index), Infos[index].fallback);
	}

	void PlayerSettings::Load(const std::function<u32(PlayerSetting setting, u32 fallback)>& read)
	{
		for (size_t index = 0; index < Count; index++)
		{
			const u32 value = read(static_cast<PlayerSetting>(index), Infos[index].fallback);
			m_values[index].store(value < Infos[index].choices ? value : Infos[index].fallback, std::memory_order_relaxed);
		}
	}

	PlayerSettings& PlayerSettings::Process()
	{
		static PlayerSettings s_process_player_settings;
		return s_process_player_settings;
	}
} // namespace AVPE
