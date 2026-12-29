#include "AVPE/KeyBindings.h"

#include <gtest/gtest.h>

#include <map>
#include <set>

namespace
{
	using AVPE::GameKey;
	using AVPE::HudCommand;
	using AVPE::KeyBindings;

	constexpr GameKey Attack = KeyBindings::For(HudCommand::Attack);
	constexpr GameKey Waypoints = KeyBindings::For(HudCommand::Waypoints);

	TEST(KeyBindings, EveryActionStartsWithAKeyAndANameOfItsOwn)
	{
		const KeyBindings keys;
		std::set<std::string_view> names;
		for (size_t index = 0; index < KeyBindings::Count; index++)
		{
			const GameKey action = static_cast<GameKey>(index);
			EXPECT_TRUE(names.insert(KeyBindings::NameOf(action)).second);
			EXPECT_TRUE(KeyBindings::CanBind(keys.KeyOf(action))) << KeyBindings::NameOf(action);
			EXPECT_EQ(keys.ActionOf(keys.KeyOf(action)), action);
			EXPECT_FALSE(keys.LabelOf(action).empty());
			EXPECT_LE(KeyBindings::ShortLabel(keys.KeyOf(action)).size(), 4u);
		}
		EXPECT_EQ(keys.LabelOf(GameKey::LastBattle), "Space");
		EXPECT_EQ(keys.LabelOf(HudCommand::Attack), "A");
	}

	TEST(KeyBindings, AKeyInUseIsSwapped)
	{
		KeyBindings keys;
		int saved = 0;
		keys.OnChange([&saved] { saved++; });
		EXPECT_EQ(keys.Bind(GameKey::ScrollUp, 'W'), Waypoints);
		EXPECT_EQ(keys.KeyOf(GameKey::ScrollUp), u32{'W'});
		EXPECT_EQ(keys.KeyOf(Waypoints), KeyBindings::Up);
		EXPECT_EQ(keys.Bind(Attack, 'T'), std::nullopt);
		EXPECT_EQ(keys.ActionOf('A'), std::nullopt);
		EXPECT_EQ(saved, 2);
		keys.Reset();
		EXPECT_EQ(keys.KeyOf(Attack), u32{'A'});
		EXPECT_EQ(saved, 3);
	}

	TEST(KeyBindings, KeysWithOneMeaningStay)
	{
		KeyBindings keys;
		for (const u32 key : {KeyBindings::Escape, KeyBindings::Return, KeyBindings::Enter, KeyBindings::FirstModifier, u32{'1'}, u32{'4'}, 0x0100003Au, 0x130u})
		{
			EXPECT_FALSE(KeyBindings::CanBind(key)) << key;
			EXPECT_EQ(keys.Bind(Attack, key), std::nullopt);
		}
		EXPECT_EQ(keys.KeyOf(Attack), u32{'A'});
		EXPECT_EQ(KeyBindings::Label(0x01000034), "F5");
	}

	TEST(KeyBindings, SavedKeysComeBackUnlessTheyClash)
	{
		std::map<std::string, u32> saved{{"Attack", 'T'}};
		const auto read = [&saved](const std::string_view name, const u32 fallback) {
			const auto found = saved.find(std::string(name));
			return found == saved.end() ? fallback : found->second;
		};
		KeyBindings keys;
		keys.Load(read);
		EXPECT_EQ(keys.KeyOf(Attack), u32{'T'});
		// It is Stop's default key, which nothing saved moves.
		saved["Attack"] = 'S';
		keys.Load(read);
		EXPECT_EQ(keys.KeyOf(Attack), u32{'S'});
		EXPECT_EQ(keys.LabelOf(KeyBindings::For(HudCommand::Stop)), "F1");
		saved["Attack"] = 'T';
		saved["Stop"] = 'T';
		keys.Load(read);
		EXPECT_EQ(keys.KeyOf(Attack), u32{'A'});
		EXPECT_EQ(keys.KeyOf(KeyBindings::For(HudCommand::Stop)), u32{'S'});
	}
} // namespace
