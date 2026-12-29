#include "AVPE/MissionHudModel.h"
#include "AVPE/MissionRecords.h"

#include <gtest/gtest.h>

#include <map>

namespace
{
	using AVPE::MissionRecords;

	class MissionRecordsTest : public testing::Test
	{
	protected:
		static constexpr u32 Hud = 0x01000000;
		static constexpr u32 Pointer = 0x01100000;
		static constexpr u32 List = 0x01200000;
		static constexpr u32 Now = 0x42480000;

		std::map<u32, u32> words{{AVPE::MissionHudModel::HudInstance, Hud}, {AVPE::MissionHudModel::PointerInstance, Pointer},
			{AVPE::Symbol::tGameTime__10CGameTimer, Now}, {Pointer + MissionRecords::SelectionOffset, List}, {List + 4, 1}};
		MissionRecords::Guest guest{
			.read = {.word = [this](const u32 address, u32* value) { *value = words[address]; return true; },
				.is_object = [](const u32 address) { return address != 0; },
				.is_address = [](const u32 address) { return address != 0; }},
			.write = [this](const u32 address, const u32 value) { words[address] = value; return true; }};
		MissionRecords records;
	};

	TEST_F(MissionRecordsTest, AddingAUnitIsNotedOnceTheGuestHasIt)
	{
		records.Step(guest, false);
		records.ExpectAdded();
		records.Step(guest, false);
		EXPECT_EQ(words[Hud + MissionRecords::AddedTimeOffset], 0u);
		words[List + 4] = 3;
		records.Step(guest, false);
		EXPECT_EQ(words[Hud + MissionRecords::AddedTimeOffset], Now);
		EXPECT_EQ(words[Hud + MissionRecords::AddedCountOffset], 2u);
		EXPECT_EQ(words[Hud + MissionRecords::AddedToOffset], 1u);
		words[List + 4] = 5;
		records.Step(guest, false);
		EXPECT_EQ(words[Hud + MissionRecords::AddedCountOffset], 2u);
	}

	TEST_F(MissionRecordsTest, AskingForTheBattleIsNoted)
	{
		constexpr u32 minimap = 0x01300000;
		constexpr u32 newest = minimap + MissionRecords::BattleEndsOffset + 3 * MissionRecords::BattleSize;
		words[minimap + MissionRecords::BattleNewestOffset] = 3;
		MissionRecords::BattleAsked(guest, minimap);
		EXPECT_EQ(words[Hud + MissionRecords::BattleTimeOffset], Now);
		EXPECT_EQ(words[newest], 0u);
		// One that is over is shown once more, one that is on is as it was.
		words[newest] = Now - 0x10000;
		MissionRecords::BattleAsked(guest, minimap);
		EXPECT_GT(words[newest], Now);
		words[newest] = Now + 0x20000;
		MissionRecords::BattleAsked(guest, minimap);
		EXPECT_EQ(words[newest], Now + 0x20000);
	}

	TEST_F(MissionRecordsTest, TheOrderCardIsUpOnlyWhileAnOrderIsPointedAt)
	{
		constexpr u32 word = Hud + (MissionRecords::OrdersSeenOffset & ~3u);
		words[word] = 0x00010101;
		records.Step(guest, true);
		EXPECT_EQ(words[word], 0x01010101u);
		records.Step(guest, false);
		EXPECT_EQ(words[word], 0x00010101u);
		// The console's own card is left alone.
		words[word] = 0x01000000;
		records.Step(guest, false);
		EXPECT_EQ(words[word], 0x01000000u);
	}
} // namespace
