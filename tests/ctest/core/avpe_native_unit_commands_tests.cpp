#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeInputCallbacks.h"
#include "AVPE/MissionIntro.h"
#include "AVPE/NativeUnitCommands.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <string_view>
#include <vector>

namespace
{
	using AVPE::NativeUnitCommands;

	class NativeUnitCommandsTest : public testing::Test
	{
	protected:
		static constexpr u32 device = 0x00900000;
		static constexpr u32 callbacks = 0x00901000;
		static constexpr u32 in_game = 0x01000000;
		static constexpr u32 pointer = 0x01005000;
		static constexpr u32 unit_menu = 0x01007000;
		static constexpr u32 group_two = 0x0100A000;
		static constexpr u32 grouping = 0x0100B000;
		static constexpr u32 event = 0x0100C000;
		static constexpr u32 hotkey_activate = AVPE::Symbol::HotKeyActivate__9GMenuItemFP10CInputData;

		std::map<u32, u32> words;
		std::map<u32, u32> handles;
		std::map<std::pair<u32, u32>, u32> members;
		std::vector<AVPE::NativeInputCallbacks::Target> queued;
		bool idle = true;
		u32 registered = 0;
		NativeUnitCommands commands;
		NativeUnitCommands::Guest guest;

		void SetUp() override
		{
			words[NativeUnitCommands::InGameMenuPointer] = in_game;
			words[in_game] = AVPE::Symbol::__vt__11GInGameMenu;
			words[in_game + NativeUnitCommands::CurrentMenuOffset] = unit_menu;
			words[unit_menu] = AVPE::Symbol::__vt__9GMarineUI;
			words[NativeUnitCommands::PointerInstance] = pointer;
			words[pointer] = AVPE::Symbol::__vt__10GAvPCamera;
			words[device + AVPE::NativeInputCallbacks::RegistryOffset] = callbacks;
			words[device + AVPE::NativeInputCallbacks::RegistryOffset + 8] = AVPE::NativeInputCallbacks::MaxCount;
			// The pointer and HUD also register; not every owner resolves as a plausible object.
			Register(0x01FFF000, 0x70000, AVPE::Symbol::ToggleFowIcon__13GDebugManagerFP10CInputData);


			guest.read.word = [this](const u32 address, u32* value) { return Lookup(words, address, value); };
			guest.read.is_object = [this](const u32 address) { return words.contains(address); };
			guest.read.handle = [this](const u32 handle, u32* value) { return Lookup(handles, handle, value); };
			guest.read.member = [this](const u32 owner, const u32 member, u32* value) {
				return Lookup(members, std::pair{owner, member}, value);
			};
			guest.dispatch_idle = [this] { return idle; };
			guest.queue = [this](const AVPE::NativeInputCallbacks::Target& target) {
				queued.push_back(target);
				return true;
			};
			guest.write_byte = [this](const u32 address, const u8 value) {
				words[address] = value;
				return true;
			};
		}

		template <typename Key>
		static bool Lookup(const std::map<Key, u32>& values, const Key key, u32* value)
		{
			const auto found = values.find(key);
			if (found == values.end())
				return false;
			*value = found->second;
			return true;
		}

		void Register(const u32 owner, const u32 handle, const u32 function)
		{
			const u32 callback = callbacks + registered * 0x18;
			words[callback + 8] = handle;
			words[callback + 0x14] = 0;
			members[{owner, callback + 0x0C}] = function;
			words[device + AVPE::NativeInputCallbacks::RegistryOffset + 4] = ++registered;
		}

		void AddItem(const u32 item, const u32 handle, const u32 sibling, const u32 text, const std::string_view label)
		{
			words[item] = AVPE::Symbol::__vt__18GCommandListButton;
			words[item + 8] = 0;
			words[item + 0x10] = sibling;
			words[item + 0x18] = handle;
			words[item + 0x110] = 0;
			words[item + 0x148] = text;
			handles[handle] = item;
			for (u32 offset = 0; offset <= label.size(); offset += 4)
			{
				u32 word = 0;
				std::memcpy(&word, label.data() + offset, std::min<size_t>(4, label.size() - offset));
				words[text + offset] = word;
			}
		}

		// The unit's own menu: group 2 on d-pad right, the event jump, and L2 grouping.
		void GuestShowsUnitMenu()
		{
			words[unit_menu] = AVPE::Symbol::__vt__9GMarineUI;
			words[unit_menu + 8] = group_two;
			AddItem(group_two, 0x40000, event, 0x0100D000, "");
			words[group_two + 0x118] = NativeUnitCommands::GroupHotkeys[1];
			AddItem(event, 0x60000, 0, 0x0100E000, "");
			words[event + 0x118] = NativeUnitCommands::EventHotkey;
			words[grouping] = NativeUnitCommands::GroupingButtonVtable;
			handles[0x50000] = grouping;
			Register(grouping, 0x50000, NativeUnitCommands::GroupingPressFunction);
			Register(grouping, 0x50000, NativeUnitCommands::GroupingReleaseFunction);
			Register(group_two, 0x40000, hotkey_activate);
			Register(event, 0x60000, hotkey_activate);
		}

		void Step() { commands.Step(device, guest); }
	};

	TEST_F(NativeUnitCommandsTest, NothingRunsDuringTheIntro)
	{
		GuestShowsUnitMenu();
		words[AVPE::MissionIntro::RunningAddress] = 1;
		ASSERT_TRUE(commands.RecallGroup(1));
		Step();
		Step();
		EXPECT_TRUE(queued.empty());
	}

	TEST_F(NativeUnitCommandsTest, OutsideAMissionNothingIsQueued)
	{
		words.erase(NativeUnitCommands::InGameMenuPointer);
		ASSERT_TRUE(commands.RecallGroup(1));
		Step();
		EXPECT_TRUE(queued.empty());
		GuestShowsUnitMenu();
		Step();
		EXPECT_TRUE(queued.empty());
	}

	TEST_F(NativeUnitCommandsTest, KeysPressedInARowAllCount)
	{
		GuestShowsUnitMenu();
		ASSERT_TRUE(commands.AssignGroup(1));
		ASSERT_TRUE(commands.RecallGroup(1));
		for (int frame = 0; frame < 5; frame++)
			Step();
		ASSERT_EQ(queued.size(), 4u);
		EXPECT_EQ(queued[2].function, NativeUnitCommands::GroupingReleaseFunction);
		EXPECT_EQ(queued[3].object, group_two);
	}

	TEST_F(NativeUnitCommandsTest, TheContextItemTellsAnEnemy)
	{
		constexpr u32 items = 0x01010000;
		constexpr u32 attack = 0x01011000;
		words[unit_menu + NativeUnitCommands::ContextItemsOffset] = items;
		words[unit_menu + NativeUnitCommands::ContextCountOffset] = 2;
		words[items] = 0;
		words[items + 4] = attack;
		// Marine_AttackDwimButton, as read from the game.
		words[attack + 0x110] = 0x87894C40;
		words[pointer + NativeUnitCommands::PointerContextOffset] = 1;
		EXPECT_TRUE(NativeUnitCommands::IsOnEnemy(guest.read));
		words[pointer + NativeUnitCommands::PointerContextOffset] = 0;
		EXPECT_FALSE(NativeUnitCommands::IsOnEnemy(guest.read));
		words[pointer + NativeUnitCommands::PointerContextOffset] = 6;
		EXPECT_FALSE(NativeUnitCommands::IsOnEnemy(guest.read));
	}

	TEST_F(NativeUnitCommandsTest, ANumberRecallsItsGroupThroughTheUnitMenu)
	{
		GuestShowsUnitMenu();
		ASSERT_TRUE(commands.RecallGroup(1));
		Step();
		ASSERT_EQ(queued.size(), 1u);
		EXPECT_EQ(queued[0].object, group_two);
		EXPECT_EQ(queued[0].function, hotkey_activate);
		Step();
		EXPECT_EQ(queued.size(), 1u);
		EXPECT_FALSE(commands.RecallGroup(4));
	}

	TEST_F(NativeUnitCommandsTest, AssigningHoldsGroupingAroundTheGroupItem)
	{
		GuestShowsUnitMenu();
		ASSERT_TRUE(commands.AssignGroup(1));
		for (int frame = 0; frame < 4; frame++)
			Step();
		ASSERT_EQ(queued.size(), 3u);
		EXPECT_EQ(queued[0].function, NativeUnitCommands::GroupingPressFunction);
		EXPECT_EQ(queued[1].object, group_two);
		EXPECT_EQ(queued[2].function, NativeUnitCommands::GroupingReleaseFunction);
	}

	TEST_F(NativeUnitCommandsTest, EscapePausesThroughTheMissionsPauseHandler)
	{
		constexpr u32 handler = 0x01012000;
		GuestShowsUnitMenu();
		ASSERT_TRUE(commands.Pause());
		Step();
		EXPECT_TRUE(queued.empty());
		words[handler] = NativeUnitCommands::PauseVtable;
		handles[0x90000] = handler;
		Register(handler, 0x90000, NativeUnitCommands::PauseFunction);
		ASSERT_TRUE(commands.Pause());
		Step();
		ASSERT_EQ(queued.size(), 1u);
		EXPECT_EQ(queued[0].object, handler);
		EXPECT_EQ(queued[0].function, NativeUnitCommands::PauseFunction);
	}

	TEST_F(NativeUnitCommandsTest, TheSecondSpecialHoldsShiftAroundTheItem)
	{
		constexpr u32 shift = 0x01013000;
		GuestShowsUnitMenu();
		words[event + 0x118] = NativeUnitCommands::SpecialHotkey;
		words[shift] = NativeUnitCommands::ShiftButtonVtable;
		handles[0xA0000] = shift;
		Register(shift, 0xA0000, NativeUnitCommands::ShiftPressFunction);
		Register(shift, 0xA0000, NativeUnitCommands::ShiftReleaseFunction);
		ASSERT_TRUE(commands.UseShiftedSpecial());
		for (int frame = 0; frame < 4; frame++)
			Step();
		ASSERT_EQ(queued.size(), 3u);
		EXPECT_EQ(queued[0].function, NativeUnitCommands::ShiftPressFunction);
		EXPECT_EQ(queued[1].object, event);
		EXPECT_EQ(queued[2].function, NativeUnitCommands::ShiftReleaseFunction);
	}

	TEST_F(NativeUnitCommandsTest, SpaceAndQFireTheirUnitMenuItems)
	{
		GuestShowsUnitMenu();
		ASSERT_TRUE(commands.JumpToEvent());
		Step();
		ASSERT_EQ(queued.size(), 1u);
		EXPECT_EQ(queued[0].object, event);
		ASSERT_TRUE(commands.JumpToBase());
		Step();
		EXPECT_EQ(queued.size(), 1u);
		words[event + 0x118] = NativeUnitCommands::SpecialHotkey;
		ASSERT_TRUE(commands.UseSpecial());
		Step();
		ASSERT_EQ(queued.size(), 2u);
		EXPECT_EQ(queued[1].object, event);
	}
} // namespace
