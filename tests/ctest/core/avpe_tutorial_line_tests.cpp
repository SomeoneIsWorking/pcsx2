#include "AVPE/TutorialLine.h"

#include <gtest/gtest.h>

#include <bit>
#include <map>

namespace
{
	using AVPE::TutorialLine;

	class TutorialLineTest : public testing::Test
	{
	protected:
		static constexpr u32 Manager = 0x01000000;
		static constexpr u32 Entries = 0x01001000;
		static constexpr u32 First = 0x01002000;
		static constexpr u32 Second = 0x01003000;
		static constexpr u32 Goal = 0x01004000;
		static constexpr u32 NextGoal = 0x01005000;

		std::map<u32, u32> words{{TutorialLine::ManagerInstance, Manager}, {Manager + TutorialLine::EntriesOffset, Entries},
			{Manager + TutorialLine::CountOffset, 1}, {Entries, First}, {Entries + 4, Second},
			{First + TutorialLine::EntryTextOffset, 0x500}, {Second + TutorialLine::EntryTextOffset, 0x600},
			{Goal + TutorialLine::ActiveOffset, 1}, {Goal + TutorialLine::TextOffset, 0x500},
			{NextGoal + TutorialLine::ActiveOffset, 1}, {NextGoal + TutorialLine::TextOffset, 0x600}};
		TutorialLine::Guest guest{
			.read = {.word = [this](const u32 address, u32* value) { *value = words[address]; return true; },
				.is_object = [](const u32 address) { return address != 0; },
				.is_address = [](const u32 address) { return address != 0; }},
			.write = [this](const u32 address, const u32 value) { words[address] = value; return true; }};
		TutorialLine line;

		void At(const float now) { words[AVPE::Symbol::tGameTime__10CGameTimer] = std::bit_cast<u32>(now); }
		void SetEnd(const u32 entry, const float end) { words[entry + TutorialLine::EntryEndOffset] = std::bit_cast<u32>(end); }
		float End(const u32 entry) { return std::bit_cast<float>(words[entry + TutorialLine::EntryEndOffset]); }
	};

	TEST_F(TutorialLineTest, ItStaysUntilTheStepIsDone)
	{
		SetEnd(First, 10.0f);
		At(5.0f);
		line.Keep(guest, Goal);
		EXPECT_EQ(End(First), 10.0f);
		At(20.0f);
		line.Keep(guest, Goal);
		EXPECT_EQ(End(First), 20.0f + TutorialLine::Rest);
		words[Goal + TutorialLine::ActiveOffset] = 0;
		At(21.0f);
		line.Keep(guest, Goal);
		EXPECT_EQ(End(First), 20.0f + TutorialLine::Rest);
	}

	TEST_F(TutorialLineTest, AMessageBehindItStillGoes)
	{
		words[Manager + TutorialLine::CountOffset] = 2;
		SetEnd(First, 10.0f);
		SetEnd(Second, 12.0f);
		At(11.0f);
		line.Keep(guest, Goal);
		EXPECT_EQ(words[Entries], Second);
		EXPECT_EQ(words[Entries + 4], First);
		EXPECT_EQ(End(Second), 12.0f);
	}

	TEST_F(TutorialLineTest, TheNextStepsLineTakesItsPlace)
	{
		SetEnd(First, 10.0f);
		At(5.0f);
		line.Keep(guest, Goal);
		words[Manager + TutorialLine::CountOffset] = 2;
		SetEnd(Second, 15.0f);
		At(20.0f);
		line.Keep(guest, NextGoal);
		line.Keep(guest, Goal);
		EXPECT_EQ(End(First), 10.0f);
		EXPECT_EQ(End(Second), 20.0f + TutorialLine::Rest);
	}
} // namespace
