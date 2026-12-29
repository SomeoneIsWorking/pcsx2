#include "AVPE/QuickSave.h"
#include "AVPE/TutorialsDone.h"

#include <gtest/gtest.h>

#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace
{
	using namespace AVPE;

	class TutorialsDoneTest : public testing::Test
	{
	protected:
		static constexpr u32 Profile = 0x01000000;
		static constexpr u32 Item = 0x01200000;
		static constexpr u32 Name = 0x01300000;

		std::map<u32, u32> words{{TutorialsDone::ProfileInstance, Profile}, {Profile + TutorialsDone::CompletedOffset, 0x11}};
		NativeProfileName::Guest guest{
			.read = {.word = [this](const u32 address, u32* value) { *value = words[address]; return true; },
				.is_object = [](const u32 address) { return address != 0 && address != Profile; },
				.is_address = [](const u32 address) { return address != 0; }},
			.write = [this](const u32 address, const u32 value) { words[address] = value; return true; }};

		void Text(const u32 address, std::string text)
		{
			text.resize((text.size() + 4) & ~std::size_t{3});
			for (u32 i = 0; i < text.size(); i += 4)
				std::memcpy(&words[address + i], text.data() + i, 4);
		}
		std::vector<u32> items;
		void AddItem(const std::string& level)
		{
			const u32 at = static_cast<u32>(items.size()) * 0x1000;
			items.push_back(Item + at);
			words[Item + at + 0x114] = Name + at;
			Text(Name + at, level);
		}
		u32 Done() { return words[Profile + TutorialsDone::CompletedOffset]; }
		std::size_t Marks()
		{
			std::vector<NativeDrawnItems::Part> parts;
			for (const u32 item : items)
				parts.push_back({item + NativeDrawnItems::PictureNodeOffset, {64, 64, 128, 96}, 0});
			return TutorialsDone::Find(guest.read, parts, 640, 448).size();
		}
	};

	TEST_F(TutorialsDoneTest, OnlyAWonTutorialIsNotedAndTheMissionsStay)
	{
		Text(TutorialsDone::LevelName, "T02/background.tbd");
		TutorialsDone::NoteEnd(guest);
		EXPECT_EQ(Done(), 0x11u);
		words[QuickSave::MissionWonAddress] = 1;
		TutorialsDone::NoteEnd(guest);
		EXPECT_EQ(Done(), 0x11u | 1u << (TutorialsDone::FirstBit + 1));
		Text(TutorialsDone::LevelName, "M02/background.tbd");
		TutorialsDone::NoteEnd(guest);
		EXPECT_EQ(Done(), 0x11u | 1u << (TutorialsDone::FirstBit + 1));
	}

	TEST_F(TutorialsDoneTest, TheItemOfAFinishedOneIsMarkedInTheMenuOfAll)
	{
		AddItem("T01/background.tbd");
		AddItem("T02/background.tbd");
		words[Profile + TutorialsDone::CompletedOffset] |= 1u << (TutorialsDone::FirstBit + 1);
		// Replay and Next Level after a tutorial.
		EXPECT_EQ(Marks(), 0u);
		AddItem("T04/background.tbd");
		EXPECT_EQ(Marks(), 1u);
		words[Profile + TutorialsDone::CompletedOffset] = 0x11;
		EXPECT_EQ(Marks(), 0u);
	}
} // namespace
