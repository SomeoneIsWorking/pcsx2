#include "AVPE/QuickSave.h"

#include "AVPE/MissionIntro.h"

#include <gtest/gtest.h>

#include <map>

namespace
{
	using AVPE::QuickSave;
	using AVPE::SaveSlots;
	using AVPE::NativeMenuInput::Result;
	using AVPE::NativeMenuInput::Status;
	namespace Symbol = AVPE::Symbol;

	constexpr u32 Hud = 0x01000000;
	constexpr u32 Profile = 0x01001000;
	constexpr u32 Defs = 0x01002000;
	constexpr u32 Def = 0x01003000;
	constexpr u32 Shell = 0x01004000;

	class QuickSaveTest : public testing::Test
	{
	protected:
		std::map<u32, u32> words{
			{Symbol::CurrentProfile, 0x65706952},
			{Symbol::CurrentProfile + QuickSave::DefProfileOffset, 0x1234},
			{QuickSave::HudInstance, Hud},
			{QuickSave::ProfileInstance, Profile},
			{Profile + QuickSave::DataSizeOffset, 0x20},
			{Profile + QuickSave::RevisionOffset, 0x1CD9DEE3},
			{Symbol::GameList, Defs},
			{Symbol::GameList + 4, 5},
			{Defs + 16, Def},
			{Def, 0x63697551},
			{Def + QuickSave::DefProfileOffset, 0x1234},
			{Def + QuickSave::DefRevisionOffset, 0x1CD9DEE3},
			{Def + QuickSave::DefDataSizeOffset, 0x20},
		};
		QuickSave::Read read{
			.word = [this](const u32 address, u32* value) { *value = words[address]; return true; },
			.is_object = [](const u32 address) { return address != 0; },
			.is_address = [](const u32 address) { return address != 0; }};
		std::atomic<QuickSave::Outcome> outcome{QuickSave::Outcome::Pending};
	};

	TEST_F(QuickSaveTest, SavesOnlyWhereTheGameCouldPause)
	{
		EXPECT_TRUE(QuickSave::CanSave(read));
		const auto refused_with = [this](const u32 address, const u32 value) {
			const u32 before = std::exchange(words[address], value);
			const bool refused = !QuickSave::CanSave(read);
			words[address] = before;
			return refused;
		};
		EXPECT_TRUE(refused_with(QuickSave::HudInstance, 0));
		EXPECT_TRUE(refused_with(Symbol::CurrentProfile, 0));
		EXPECT_TRUE(refused_with(QuickSave::MissionOverAddress & ~3u, 0x100));
		EXPECT_TRUE(refused_with(Hud + QuickSave::HudBusyOffset, 0x1));
		EXPECT_TRUE(refused_with(Hud + QuickSave::HudBusyOffset, 0x100));
		EXPECT_TRUE(refused_with(AVPE::MissionIntro::RunningAddress & ~3u, ~0u));
	}

	TEST_F(QuickSaveTest, OnlyAWholeSaveOfThisProfileCounts)
	{
		EXPECT_TRUE(QuickSave::IsListed(read, 4));
		for (const u32 address : {Def, Def + QuickSave::DefProfileOffset, Def + QuickSave::DefRevisionOffset, Def + QuickSave::DefDataSizeOffset, Defs + 16})
		{
			const u32 before = std::exchange(words[address], 0);
			EXPECT_FALSE(QuickSave::IsListed(read, 4)) << std::hex << address;
			words[address] = before;
		}
		words[Symbol::GameList + 4] = 4;
		EXPECT_FALSE(QuickSave::IsListed(read, 4));
	}

	TEST_F(QuickSaveTest, TheCountOfSavesIsPutBackBeforeAnythingElse)
	{
		for (const auto& calls : {QuickSave::SaveCalls(Profile, 4, "Quick save", &outcome, read), QuickSave::LoadCalls(Profile, 4, Shell, &outcome, read)})
		{
			u64 slots = SaveSlots::OfTheGame;
			for (const auto& call : calls)
			{
				if (call.function == Symbol::memset)
				{
					EXPECT_EQ(call.arguments[0], Profile + SaveSlots::CountOffset);
					EXPECT_EQ(call.arguments[2], 1u);
					slots = call.arguments[1];
				}
				else if (slots != SaveSlots::OfTheGame)
				{
					// Only the listing runs with five.
					EXPECT_EQ(call.function, Symbol::GameName__8CProfileFi);
				}
			}
			EXPECT_EQ(slots, SaveSlots::OfTheGame);
		}
	}

	TEST_F(QuickSaveTest, WithoutASaveNothingIsLoaded)
	{
		const auto calls = QuickSave::LoadCalls(Profile, 4, Shell, &outcome, read);
		EXPECT_EQ(calls.back().function, Symbol::LoadGame__6CShellFi);
		EXPECT_TRUE(calls.back().can_execute());
		EXPECT_EQ(outcome.load(), QuickSave::Outcome::Done);
		words[Def] = 0;
		EXPECT_FALSE(calls.back().can_execute());
		EXPECT_EQ(outcome.load(), QuickSave::Outcome::Failed);
	}

	TEST(QuickSave, LoadsFromAMissionAndFromMenusWithoutTheSavesOwnLists)
	{
		Result none;
		none.status = Status::MenuUnavailable;
		EXPECT_TRUE(QuickSave::LoadsFrom(none, true, false));
		// A film, the demo or a load.
		EXPECT_FALSE(QuickSave::LoadsFrom(none, false, false));
		Result menu;
		menu.status = Status::Success;
		menu.menu_vtable = Symbol::__vt__9GMainMenu;
		EXPECT_TRUE(QuickSave::LoadsFrom(menu, false, false));
		// "Press Enter to Continue" of a mission's end, and the one after a new profile.
		menu.menu_vtable = Symbol::__vt__23GPressKeyToContinueMenu;
		EXPECT_TRUE(QuickSave::LoadsFrom(menu, true, false));
		EXPECT_FALSE(QuickSave::LoadsFrom(menu, false, false));
		// The profile gets the next mission after it.
		EXPECT_FALSE(QuickSave::LoadsFrom(menu, true, true));
		EXPECT_FALSE(QuickSave::LoadsFrom(none, true, true));
		menu.menu_vtable = Symbol::__vt__15GMissionEndMenu;
		EXPECT_TRUE(QuickSave::LoadsFrom(menu, true, true));
		menu.menu_vtable = Symbol::__vt__13GLoadGameMenu;
		EXPECT_FALSE(QuickSave::LoadsFrom(menu, true, false));
	}

	TEST(QuickSave, ALoadAfterAWinGoesOnToTheScreenThatFollowsIt)
	{
		Result menu;
		menu.status = Status::MenuUnavailable;
		EXPECT_EQ(QuickSave::StepAfterWin(menu), QuickSave::AfterWin::Wait);
		menu.status = Status::Success;
		menu.menu_vtable = Symbol::__vt__23GPressKeyToContinueMenu;
		EXPECT_EQ(QuickSave::StepAfterWin(menu), QuickSave::AfterWin::GoOn);
		menu.menu_vtable = Symbol::__vt__23GEndGameSaveProfileMenu;
		EXPECT_EQ(QuickSave::StepAfterWin(menu), QuickSave::AfterWin::Wait);
		menu.menu_vtable = Symbol::__vt__15GMissionEndMenu;
		EXPECT_EQ(QuickSave::StepAfterWin(menu), QuickSave::AfterWin::Load);
	}

	TEST(QuickSave, AnAutosaveIsDueByTheGamesOwnTime)
	{
		QuickSave::PlayedTime played;
		// The time of a loaded save, or of the mission before.
		float time = 900.0f;
		EXPECT_FALSE(played.Step(Hud, time));
		const auto play = [&](const float seconds, const u32 mission) {
			bool due = false;
			for (const float end = time + seconds; time < end; time += 1.0f)
				due = played.Step(mission, time);
			return due;
		};
		EXPECT_FALSE(play(QuickSave::AutosaveInterval - 5.0f, Hud));
		// The time stands still in a menu.
		for (int frame = 0; frame < 1000; frame++)
			EXPECT_FALSE(played.Step(Hud, time));
		EXPECT_TRUE(play(10.0f, Hud));
		played.Restart();
		EXPECT_FALSE(play(10.0f, Hud));
		EXPECT_FALSE(play(QuickSave::AutosaveInterval - 5.0f, Hud + 16));
		// A save loaded, earlier or later.
		time = 10.0f;
		EXPECT_FALSE(play(QuickSave::AutosaveInterval - 5.0f, Hud + 16));
		time += 500.0f;
		EXPECT_FALSE(play(QuickSave::AutosaveInterval - 5.0f, Hud + 16));
	}
} // namespace
