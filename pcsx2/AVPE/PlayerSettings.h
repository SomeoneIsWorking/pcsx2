// What the player chooses on the game's settings page. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <array>
#include <atomic>
#include <functional>
#include <string>
#include <string_view>

namespace AVPE
{
	enum class PlayerSetting : u8
	{
		FullScreen,
		// 0 covers the window, else a multiple of the PS2's.
		Resolution,
		// 0 for the PS2's: then none of those down to SmoothEdges counts.
		Look,
		FinerTextures,
		Light,
		SoftMist,
		// 0 for none, else its level is 2 to the power of this.
		TextureFilter,
		SmoothEdges,
		VerticalSync,
		// 0 for the PS2's 30, 1 for 60.
		FrameRate,
		Autosaves,
		// How fast the keys and the picture's edges move the view, by ScrollPace.
		ScrollSpeed,
		// In memory, for the report of a problem.
		KeepSeconds,
	};

	// The choices alone; the host applies and keeps them.
	class PlayerSettings final
	{
	public:
		static inline constexpr size_t Count = static_cast<size_t>(PlayerSetting::KeepSeconds) + 1;

		PlayerSettings();

		static std::string_view Title(PlayerSetting setting);
		std::string_view Advice(PlayerSetting setting) const;
		static u32 Default(PlayerSetting setting);
		// Choices are the numbers from 0 to one below this.
		static u32 Choices(PlayerSetting setting);
		// Times the normal speed.
		static float ScrollPace(u32 choice);
		static std::string Label(PlayerSetting setting, u32 choice);
		// What its row says: the choice, or what the PC lacks for it.
		std::string Shown(PlayerSetting setting) const;

		u32 ValueOf(const PlayerSetting setting) const { return m_values[static_cast<size_t>(setting)].load(std::memory_order_relaxed); }
		bool IsOn(const PlayerSetting setting) const { return ValueOf(setting) != 0; }

		// The choice, or 0 for one that the PS2's look sets aside.
		u32 InForce(PlayerSetting setting) const;
		static bool BelongsToLook(const PlayerSetting setting) { return setting > PlayerSetting::Look && setting <= PlayerSetting::SmoothEdges; }

		// Any thread. Whether the graphics system in use can put light and mist on the world and give small pictures for the recording: Vulkan does.
		void CanLight(const bool can) { m_can_light.store(can, std::memory_order_relaxed); }
		bool IsPossible(PlayerSetting setting) const;

		// Any thread. A choice there is not changes nothing.
		void Choose(PlayerSetting setting, u32 choice);
		// The next choice or the one before, and around at the ends. One that is not possible stays as it is.
		void Turn(PlayerSetting setting, bool forward);
		void Reset();

		// From saved settings, before OnChange.
		void Load(const std::function<u32(PlayerSetting setting, u32 fallback)>& read);
		// Called on the thread that chose, after the change.
		void OnChange(std::function<void(PlayerSetting setting)> apply) { m_apply = std::move(apply); }

		static PlayerSettings& Process();

	private:
		std::array<std::atomic<u32>, Count> m_values;
		std::atomic<bool> m_can_light{true};
		std::function<void(PlayerSetting setting)> m_apply;
	};
} // namespace AVPE
