#include "AVPE/NativeSaveFolder.h"
#include "AVPE/SaveSlots.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>

namespace
{
	using AVPE::SaveSlots;
	namespace Symbol = AVPE::Symbol;
	using Save = SaveSlots::Save;

	TEST(SaveSlots, ThereAreAFewAutosavesAndTheOldestGivesWay)
	{
		std::vector<Save> saves;
		EXPECT_EQ(SaveSlots::ForAutosave(saves), 4u);
		EXPECT_EQ(SaveSlots::ForQuickSave(saves), 4u);
		saves = {{0, "Autosave\nMarine 1", 1}, {4, "Autosave\nMarine 1", 30}, {5, "Quick save\nMarine 1", 10}, {6, "Autosave\nMarine 1", 20}};
		EXPECT_EQ(SaveSlots::ForAutosave(saves), 7u);
		EXPECT_EQ(SaveSlots::ForQuickSave(saves), 5u);
		saves.push_back({7, "Autosave\nMarine 2", 40});
		EXPECT_EQ(SaveSlots::ForAutosave(saves), 6u);
		// The autosaves never take the last slot from a quick save to come.
		std::erase_if(saves, std::mem_fn(&Save::IsQuick));
		EXPECT_EQ(SaveSlots::ForAutosave(saves), 6u);
		EXPECT_EQ(SaveSlots::ForQuickSave(saves), 5u);
	}

	TEST(SaveSlots, OnlyWhatHasATitleIsASave)
	{
		const std::filesystem::path root = std::filesystem::path(AVPE_TEST_SCRATCH_ROOT) / "save-slots";
		std::filesystem::remove_all(root);
		std::filesystem::create_directories(root / "BASLUS-20147AB");
		const auto write = [&root](const char* const name, const std::string& title) {
			std::string bytes = title;
			bytes.resize(0x118);
			std::ofstream(root / "BASLUS-20147AB" / name, std::ios::binary) << bytes;
		};
		write("0.SAV", "Ripley\nMarine 1");
		write("4.SAV", "Quick save\nMarine 1");
		write("5.SAV", "");
		write("6.SAV", "Autosave\nMarine 2");
		write("9.SAV", "Autosave\nMarine 2");
		const AVPE::NativeSaveFolder folder(root);
		const std::vector<Save> saves = SaveSlots::In(folder, "BASLUS-20147AB");
		ASSERT_EQ(saves.size(), 3u);
		EXPECT_EQ(saves[0].slot, 0u);
		EXPECT_FALSE(saves[0].IsAutomatic());
		EXPECT_TRUE(saves[1].IsQuick());
		EXPECT_EQ(saves[2].slot, 6u);
		EXPECT_EQ(saves[2].title, "Autosave\nMarine 2");
		EXPECT_TRUE(saves[2].IsAutomatic());
		EXPECT_TRUE(SaveSlots::In(folder, "").empty());
		EXPECT_TRUE(SaveSlots::In(folder, "BASLUS-20147CD").empty());
	}

	TEST(SaveSlots, TitlesReadAsTheGamesOwn)
	{
		std::tm now{};
		now.tm_year = 126;
		now.tm_mon = 11;
		now.tm_mday = 4;
		now.tm_hour = 9;
		now.tm_min = 5;
		now.tm_sec = 7;
		EXPECT_EQ(SaveSlots::TitleOf("Autosave", "Marine 1", now), "Autosave\nMarine 1\n2026/12/04 09:05:07");
		const std::time_t made = SaveSlots::WhenMade("Ripley\nMarine 1\n2026/12/24 3:02:30", 1);
		EXPECT_EQ(SaveSlots::WhenMade("Autosave\n2026/12/24 03:02:37", 1), made + 7);
		EXPECT_EQ(SaveSlots::WhenMade("DAMAGED SAVEGAME", 1), 1);
		EXPECT_EQ(SaveSlots::TitleOf("Quick save", "", now), "Quick save\n2026/12/04 09:05:07");
	}

	class SaveSlotsGuestTest : public testing::Test
	{
	protected:
		static constexpr u32 Profile = 0x01001000;
		static constexpr u32 Shell = 0x01002000;
		static constexpr u32 Menu = 0x01003000;
		static constexpr u32 Texts = 0x01004000;

		std::map<u32, u32> words{{SaveSlots::ProfileInstance, Profile}, {Symbol::pThe__6CShell, Shell}};
		AVPE::NativeProfileName::Guest guest{
			.read = {
				.word = [this](const u32 address, u32* value) { *value = words[address]; return true; },
				.is_object = [](const u32 address) { return address != 0; },
				.is_address = [](const u32 address) { return address != 0; }},
			.write = [this](const u32 address, const u32 value) { words[address] = value; return true; }};

		void Text(const u32 address, const std::string& text)
		{
			for (u32 offset = 0; offset <= text.size(); offset += 4)
			{
				u32 word = 0;
				std::memcpy(&word, text.data() + offset, std::min<size_t>(4, text.size() - offset));
				words[address + offset] = word;
			}
		}

		std::string Mission(const std::string& level)
		{
			Text(Shell, level);
			return SaveSlots::MissionName(guest.read);
		}
	};

	TEST_F(SaveSlotsGuestTest, AMissionHasTheNumberTheMenusGiveIt)
	{
		constexpr std::array<std::array<const char*, 2>, 4> Levels{{{"A01/background.tbd", "A1"}, {"M05/background.tbd", "M4"}, {"P02/background.tbd", "P2"}, {"T01/background.tbd", "MT1"}}};
		for (u32 index = 0; index < Levels.size(); index++)
		{
			const u32 texts = Texts + index * 0x100;
			Text(texts, Levels[index][0]);
			Text(texts + 0x80, Levels[index][1]);
			words[Symbol::LevelList + index * 0x10] = texts;
			words[Symbol::LevelList + index * 0x10 + 8] = texts + 0x80;
		}
		EXPECT_EQ(Mission("M05/Background.tbd"), "Marine 4");
		EXPECT_EQ(Mission("A01/background.tbd"), "Alien 1");
		EXPECT_EQ(Mission("P02/background.tbd"), "Predator 2");
		EXPECT_EQ(Mission("T01/background.tbd"), "");
		EXPECT_EQ(Mission("front.tbd"), "");
		EXPECT_EQ(Mission(""), "");
	}

	TEST_F(SaveSlotsGuestTest, TheLoadMenuListsWhatThereIsAndTheNewestFirst)
	{
		SaveSlots slots;
		const std::vector<Save> saves{{1, "Ripley", 5}, {4, "Quick save", 9}, {6, "Autosave", 7}};
		const auto rows = [&](const u32 vtable, const bool shown, const std::vector<Save>& in) {
			words[Menu] = vtable;
			slots.Count(guest, Menu, shown, in);
			const u32 count = words[Profile + SaveSlots::CountOffset];
			// As the menu does.
			std::vector<u32> listed;
			for (u32 row = slots.NextRow(0); row < count; row = slots.NextRow(row + 1))
				listed.push_back(row);
			return listed;
		};
		EXPECT_EQ(rows(Symbol::__vt__13GLoadGameMenu, true, saves), (std::vector<u32>{4, 6, 1}));
		EXPECT_EQ(words[Profile + SaveSlots::CountOffset], 7u);
		const std::vector<u32> original{0, 1, 2, 3};
		EXPECT_EQ(rows(Symbol::__vt__13GLoadGameMenu, true, {}), original);
		EXPECT_EQ(rows(Symbol::__vt__13GLoadGameMenu, false, saves), original);
		EXPECT_EQ(rows(Symbol::__vt__13GSaveGameMenu, true, saves), original);
	}
} // namespace
