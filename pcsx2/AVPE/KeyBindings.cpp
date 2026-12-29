// Which key does what in a mission. Fork-local.

#include "AVPE/KeyBindings.h"

#include <algorithm>
#include <utility>

namespace AVPE
{
	namespace
	{
		constexpr u32 FirstFunctionKey = 0x01000030;
		constexpr u32 LastFunctionKey = 0x0100003B;
		constexpr u32 FullScreenKey = 0x0100003A;

		struct NamedKey
		{
			u32 key;
			const char* label;
			const char* short_label;
		};
		constexpr std::array<NamedKey, 13> NamedKeys{{
			{KeyBindings::Space, "Space", "Spc"},
			{KeyBindings::Tab, "Tab", "Tab"},
			{KeyBindings::Backspace, "Backspace", "Bksp"},
			{0x01000006, "Insert", "Ins"},
			{0x01000007, "Delete", "Del"},
			{0x01000010, "Home", "Home"},
			{0x01000011, "End", "End"},
			{KeyBindings::Left, "Left", "Left"},
			{KeyBindings::Up, "Up", "Up"},
			{KeyBindings::Right, "Right", "Rght"},
			{KeyBindings::Down, "Down", "Down"},
			{0x01000016, "Page Up", "PgUp"},
			{0x01000017, "Page Down", "PgDn"},
		}};

		struct NamedAction
		{
			const char* name;
			u32 key;
		};
		constexpr std::array<NamedAction, static_cast<size_t>(GameKey::FirstOrder)> NamedActions{{
			{"ScrollUp", KeyBindings::Up},
			{"ScrollDown", KeyBindings::Down},
			{"ScrollLeft", KeyBindings::Left},
			{"ScrollRight", KeyBindings::Right},
			{"LastBattle", KeyBindings::Space},
			{"Base", KeyBindings::Backspace},
			{"QuickSave", FirstFunctionKey + 4},
			{"QuickLoad", FirstFunctionKey + 8},
			{"AllUnits", FirstFunctionKey + 1},
		}};
		constexpr std::array<const char*, KeyBindings::Orders> OrderNames{"Move", "Attack", "Patrol", "Follow", "Waypoints", "Aggressive",
			"Defensive", "StandGround", "NoAttack", "Stop", "Gather", "Special", "SecondSpecial", "Reinforce"};

		const NamedKey* Named(const u32 key)
		{
			const auto named = std::ranges::find(NamedKeys, key, &NamedKey::key);
			return named == NamedKeys.end() ? nullptr : &*named;
		}

		std::string Printed(const u32 key)
		{
			return key >= FirstFunctionKey && key <= LastFunctionKey ? "F" + std::to_string(key - FirstFunctionKey + 1) : std::string(1, static_cast<char>(key));
		}

		KeyBindings s_process_key_bindings;
	} // namespace

	KeyBindings::KeyBindings()
	{
		for (size_t action = 0; action < Count; action++)
			m_keys[action].store(Default(static_cast<GameKey>(action)), std::memory_order_relaxed);
	}

	std::optional<HudCommand> KeyBindings::OrderOf(const GameKey action)
	{
		if (action < GameKey::FirstOrder)
			return std::nullopt;
		return static_cast<HudCommand>(static_cast<u8>(action) - static_cast<u8>(GameKey::FirstOrder));
	}

	std::string_view KeyBindings::NameOf(const GameKey action)
	{
		const std::optional<HudCommand> order = OrderOf(action);
		return order.has_value() ? OrderNames[static_cast<size_t>(*order)] : NamedActions[static_cast<size_t>(action)].name;
	}

	u32 KeyBindings::Default(const GameKey action)
	{
		const std::optional<HudCommand> order = OrderOf(action);
		return order.has_value() ? static_cast<u32>(MissionHudLayout::Info(*order).default_key) : NamedActions[static_cast<size_t>(action)].key;
	}

	bool KeyBindings::CanBind(const u32 key)
	{
		if (key >= '1' && key <= '4')
			return false;
		// The capitals stand for the letters; what is above them is printed with Shift or by few keyboards.
		return (key > Space && key <= '`') || Named(key) != nullptr ||
		       (key >= FirstFunctionKey && key <= LastFunctionKey && key != FullScreenKey);
	}

	std::string KeyBindings::Label(const u32 key)
	{
		const NamedKey* const named = Named(key);
		return named != nullptr ? named->label : Printed(key);
	}

	std::string KeyBindings::ShortLabel(const u32 key)
	{
		const NamedKey* const named = Named(key);
		return named != nullptr ? named->short_label : Printed(key);
	}

	std::optional<GameKey> KeyBindings::ActionOf(const u32 key) const
	{
		for (size_t action = 0; action < Count; action++)
		{
			if (m_keys[action].load(std::memory_order_relaxed) == key)
				return static_cast<GameKey>(action);
		}
		return std::nullopt;
	}

	std::optional<GameKey> KeyBindings::Bind(const GameKey action, const u32 key)
	{
		std::optional<GameKey> other = ActionOf(key);
		if (!CanBind(key) || other == action)
			return std::nullopt;
		if (other.has_value())
			m_keys[static_cast<size_t>(*other)].store(KeyOf(action), std::memory_order_relaxed);
		m_keys[static_cast<size_t>(action)].store(key, std::memory_order_relaxed);
		if (m_save)
			m_save();
		return other;
	}

	void KeyBindings::Reset()
	{
		for (size_t action = 0; action < Count; action++)
			m_keys[action].store(Default(static_cast<GameKey>(action)), std::memory_order_relaxed);
		if (m_save)
			m_save();
	}

	void KeyBindings::Load(const std::function<u32(std::string_view name, u32 fallback)>& read)
	{
		std::array<u32, Count> keys{};
		for (size_t action = 0; action < Count; action++)
			keys[action] = read(NameOf(static_cast<GameKey>(action)), 0);
		const auto is_free = [&keys](const u32 key) { return std::ranges::find(keys, key) == keys.end(); };
		for (size_t action = 0; action < Count; action++)
		{
			if (keys[action] != 0)
				continue;
			keys[action] = Default(static_cast<GameKey>(action));
			if (std::ranges::count(keys, keys[action]) == 1)
				continue;
			for (u32 key = FirstFunctionKey; key <= LastFunctionKey; key++)
			{
				if (CanBind(key) && is_free(key))
				{
					keys[action] = key;
					break;
				}
			}
		}
		std::array<u32, Count> sorted = keys;
		std::ranges::sort(sorted);
		const bool usable = std::ranges::all_of(keys, CanBind) && std::ranges::adjacent_find(sorted) == sorted.end();
		for (size_t action = 0; action < Count; action++)
			m_keys[action].store(usable ? keys[action] : Default(static_cast<GameKey>(action)), std::memory_order_relaxed);
	}

	KeyBindings& KeyBindings::Process()
	{
		return s_process_key_bindings;
	}
} // namespace AVPE
