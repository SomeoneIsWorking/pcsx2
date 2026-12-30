// Which key does what in a mission. Fork-local.

#pragma once

#include "AVPE/MissionHudLayout.h"

#include "common/Pcsx2Defs.h"

#include <array>
#include <atomic>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace AVPE
{
	// What the player can put on another key: these, then the bar's orders as HudCommand has them.
	enum class GameKey : u8
	{
		ScrollUp,
		ScrollDown,
		ScrollLeft,
		ScrollRight,
		LastBattle,
		Base,
		QuickSave,
		QuickLoad,
		AllUnits,
		FirstOrder,
	};

	// Changed by the Controls page on the host's input thread, read by any.
	class KeyBindings final
	{
	public:
		// Key codes are Qt's: ASCII for what a key prints, its own numbers for the others.
		static inline constexpr u32 Space = 0x20;
		static inline constexpr u32 Escape = 0x01000000;
		static inline constexpr u32 Tab = 0x01000001;
		static inline constexpr u32 Backspace = 0x01000003;
		static inline constexpr u32 Return = 0x01000004;
		static inline constexpr u32 Enter = 0x01000005;
		static inline constexpr u32 Left = 0x01000012;
		static inline constexpr u32 Up = 0x01000013;
		static inline constexpr u32 Right = 0x01000014;
		static inline constexpr u32 Down = 0x01000015;
		// Opens the report of a problem while no order is on it: F8.
		static inline constexpr u32 Report = 0x01000037;
		static inline constexpr u32 FirstModifier = 0x01000020;
		static inline constexpr u32 LastModifier = 0x01000023;

		static inline constexpr size_t Orders = static_cast<size_t>(HudCommand::Reinforce) + 1;
		static inline constexpr size_t Count = static_cast<size_t>(GameKey::FirstOrder) + Orders;

		KeyBindings();

		static constexpr GameKey For(const HudCommand order) { return static_cast<GameKey>(static_cast<u8>(GameKey::FirstOrder) + static_cast<u8>(order)); }
		static std::optional<HudCommand> OrderOf(GameKey action);
		// The name it has in the settings file and in the tutorials' wording.
		static std::string_view NameOf(GameKey action);
		static u32 Default(GameKey action);

		// Not the keys with one fixed meaning: Esc, Enter, F11, the groups' numbers and the modifiers.
		static bool CanBind(u32 key);
		// What stands on the key; the short one fits the corner of an order's button.
		static std::string Label(u32 key);
		static std::string ShortLabel(u32 key);

		u32 KeyOf(GameKey action) const { return m_keys[static_cast<size_t>(action)].load(std::memory_order_relaxed); }
		std::optional<GameKey> ActionOf(u32 key) const;
		std::string LabelOf(const GameKey action) const { return Label(KeyOf(action)); }
		std::string LabelOf(const HudCommand order) const { return LabelOf(For(order)); }

		// An action that had the key takes the old one of this, so none is ever without; that one is returned.
		std::optional<GameKey> Bind(GameKey action, u32 key);
		void Reset();

		// From saved settings; keys that cannot be, or are there twice, give all of them back their defaults. An action newer
		// than the settings gets a key that is free.
		void Load(const std::function<u32(std::string_view name, u32 fallback)>& read);
		void OnChange(std::function<void()> save) { m_save = std::move(save); }

		static KeyBindings& Process();

	private:
		std::array<std::atomic<u32>, Count> m_keys;
		std::function<void()> m_save;
	};
} // namespace AVPE
