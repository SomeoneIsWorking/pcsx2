#include "pcsx2/AVPE/GuestSymbols.h"
#include "pcsx2/AVPE/NativeClock.h"
#include "pcsx2/AVPE/NativeSaveCalls.h"
#include "pcsx2/AVPE/NativeSaveFolder.h"
#include "pcsx2/AVPE/NativeSaveImport.h"
#include "pcsx2/AVPE/NativeSaveSearch.h"

#include "common/FileSystem.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace
{
	using AVPE::NativeSaveCalls;
	using AVPE::NativeSaveFolder;
	namespace Symbol = AVPE::Symbol;

	constexpr u32 WriteAnew = 0x202;
	constexpr u32 ReadOnly = 0x1;

	class NativeSavesTest : public testing::Test
	{
	protected:
		void SetUp() override
		{
			m_root = std::filesystem::path(testing::TempDir()) / "avpe-saves-test";
			std::filesystem::remove_all(m_root);
			std::filesystem::create_directories(m_root);
			s_memory.assign(0x4000, 0);
		}
		void TearDown() override { std::filesystem::remove_all(m_root); }

		static bool Read(const u32 address, void* const to, const u32 size)
		{
			if (address + size > s_memory.size())
				return false;
			std::memcpy(to, s_memory.data() + address, size);
			return true;
		}
		static bool Write(const u32 address, const void* const from, const u32 size)
		{
			if (address + size > s_memory.size())
				return false;
			std::memcpy(s_memory.data() + address, from, size);
			return true;
		}
		static void Text(const u32 address, const std::string& text) { Write(address, text.c_str(), static_cast<u32>(text.size()) + 1); }
		static u32 Word(const u32 address)
		{
			u32 word = 0;
			Read(address, &word, sizeof(word));
			return word;
		}

		static inline std::vector<u8> s_memory;
		static constexpr NativeSaveCalls::Guest Guest{Read, Write};
		std::filesystem::path m_root;
	};

	TEST_F(NativeSavesTest, FileChangesOnlyWhenItIsClosed)
	{
		NativeSaveFolder saves(m_root);
		// The game asks for ./GAME, and later for /GAME.
		EXPECT_EQ(saves.MakeFolder("./GAME"), 0);
		EXPECT_EQ(saves.MakeFolder("/GAME"), NativeSaveFolder::NoEntry);
		EXPECT_EQ(saves.Open("/GAME/0.SAV", ReadOnly), NativeSaveFolder::NoEntry);
		EXPECT_EQ(saves.Open("/OTHER/0.SAV", WriteAnew), NativeSaveFolder::NoEntry);

		const s32 file = saves.Open("/GAME/0.SAV", WriteAnew);
		ASSERT_GE(file, 0);
		EXPECT_EQ(saves.Write(file, std::vector<u8>{1, 2, 3, 4}), 4);
		EXPECT_EQ(saves.Seek(file, 0, 0), 0);
		EXPECT_EQ(saves.Write(file, std::vector<u8>{9}), 1);
		EXPECT_FALSE(std::filesystem::exists(m_root / "GAME" / "0.SAV"));
		EXPECT_EQ(saves.Close(file), 0);
		EXPECT_EQ(saves.Close(file), NativeSaveFolder::Denied);

		const s32 again = saves.Open("GAME/0.SAV", ReadOnly);
		ASSERT_GE(again, 0);
		std::vector<u8> bytes(8);
		EXPECT_EQ(saves.Read(again, bytes), 4);
		EXPECT_EQ(bytes[0], 9);
		EXPECT_EQ(bytes[3], 4);
		EXPECT_EQ(saves.Write(again, bytes), NativeSaveFolder::Denied);
		EXPECT_EQ(saves.Close(again), 0);

		EXPECT_EQ(saves.Delete("/GAME"), NativeSaveFolder::NotEmpty);
		EXPECT_EQ(saves.Delete("/GAME/0.SAV"), 0);
		EXPECT_EQ(saves.Delete("/GAME"), 0);
		EXPECT_EQ(saves.Delete("/"), NativeSaveFolder::NoEntry);
	}

	TEST_F(NativeSavesTest, NamesStayInsideTheFolder)
	{
		NativeSaveFolder saves(m_root / "inside");
		EXPECT_EQ(saves.MakeFolder("../outside"), NativeSaveFolder::NoEntry);
		EXPECT_EQ(saves.Open("/../secret", WriteAnew), NativeSaveFolder::NoEntry);
		EXPECT_TRUE(saves.List("/../*").empty());
	}

	TEST_F(NativeSavesTest, CallsAreDoneBeforeTheyAreWaitedFor)
	{
		constexpr u32 Name = 0x100;
		constexpr u32 Result = 0x200;
		constexpr u32 Bytes = 0x300;
		constexpr u32 Table = 0x1000;
		NativeSaveCalls calls;
		EXPECT_FALSE(calls.ShouldInstrumentEePc(Symbol::sceMcOpen));
		calls.Use(m_root);
		EXPECT_TRUE(calls.ShouldInstrumentEePc(Symbol::sceMcOpen));
		const auto call = [&](const u32 function, const NativeSaveCalls::Arguments& arguments) {
			EXPECT_EQ(calls.Answer(function, arguments, Guest), 0);
			EXPECT_EQ(calls.Answer(Symbol::sceMcSync, {0, 0, Result}, Guest), 1);
			return static_cast<s32>(Word(Result));
		};
		EXPECT_EQ(calls.Answer(Symbol::sceMcSync, {0, 0, Result}, Guest), -1);

		EXPECT_EQ(call(Symbol::sceMcGetInfo, {0, 0, 0x400, 0x404, 0x408}), 0);
		EXPECT_EQ(Word(0x400), 2u);
		EXPECT_GT(Word(0x404), 2000u);
		EXPECT_EQ(Word(0x408), 1u);

		Text(Name, "/BASLUS-20147AAAA0001");
		EXPECT_EQ(call(Symbol::sceMcMkdir, {0, 0, Name}), 0);
		Text(Name, "/BASLUS-20147BBBB0002");
		EXPECT_EQ(call(Symbol::sceMcMkdir, {0, 0, Name}), 0);
		Text(Name, "/BASLUS-20147BBBB0002/0.SAV");
		const s32 file = call(Symbol::sceMcOpen, {0, 0, Name, WriteAnew});
		ASSERT_GE(file, 0);
		Text(Bytes, "alien");
		EXPECT_EQ(call(Symbol::sceMcWrite, {static_cast<u32>(file), Bytes, 5}), 5);
		EXPECT_EQ(call(Symbol::sceMcClose, {static_cast<u32>(file)}), 0);

		// One entry at a time, as the game goes through a longer list.
		Text(Name, "/BASLUS-20147*");
		EXPECT_EQ(call(Symbol::sceMcGetDir, {0, 0, Name, 0, 1, Table}), 1);
		EXPECT_STREQ(reinterpret_cast<const char*>(s_memory.data() + Table + 0x20), "BASLUS-20147AAAA0001");
		EXPECT_EQ(Word(Table + 0x10), 0u);
		EXPECT_EQ(call(Symbol::sceMcGetDir, {0, 0, Name, 1, 1, Table}), 1);
		EXPECT_STREQ(reinterpret_cast<const char*>(s_memory.data() + Table + 0x20), "BASLUS-20147BBBB0002");
		EXPECT_EQ(call(Symbol::sceMcGetDir, {0, 0, Name, 1, 1, Table}), 0);
		Text(Name, "/BASLUS-20147BBBB0002/0.SAV");
		EXPECT_EQ(call(Symbol::sceMcGetDir, {0, 0, Name, 0, 1, Table}), 1);
		EXPECT_EQ(Word(Table + 0x10), 5u);
	}

	// A card of 64 clusters: header, indirect table, allocation table, then data.
	class TestCard
	{
	public:
		TestCard()
		{
			std::memcpy(m_image.data(), "Sony PS2 Memory Card Format ", 28);
			Put(0, 0x30, Clusters);
			Put(0, 0x34, FirstData);
			Put(0, 0x3C, 0);
			Put(0, 0x50, 1);
			Put(1, 0, 2);
		}
		void Chain(const u32 cluster, const u32 next) { Put(2, cluster * 4, 0x80000000 | next); }
		void Entry(const u32 cluster, const u32 half, const u16 mode, const u32 length, const u32 first, const char* const name)
		{
			Put(FirstData + cluster, half * 512, mode);
			Put(FirstData + cluster, half * 512 + 0x04, length);
			Put(FirstData + cluster, half * 512 + 0x10, first);
			std::strcpy(reinterpret_cast<char*>(m_image.data()) + Place(FirstData + cluster, half * 512 + 0x40), name);
		}
		void Fill(const u32 cluster, const u8 value)
		{
			for (u32 byte = 0; byte < 1024; byte++)
				m_image[Place(FirstData + cluster, byte)] = value;
		}
		std::vector<u8> m_image = std::vector<u8>(static_cast<size_t>(Clusters) * 1056);

	private:
		static constexpr u32 Clusters = 64;
		static constexpr u32 FirstData = 3;
		static size_t Place(const u32 cluster, const u32 byte) { return cluster * size_t{1056} + byte / 512 * 528 + byte % 512; }
		void Put(const u32 cluster, const u32 byte, const u32 value) { std::memcpy(m_image.data() + Place(cluster, byte), &value, 4); }
	};

	TestCard CardWithOneSave()
	{
		constexpr u32 Last = 0x7FFFFFFF;
		TestCard card;
		card.Entry(0, 0, 0x8427, 4, 0, ".");
		card.Entry(0, 1, 0x8427, 0, 0, "..");
		card.Entry(1, 0, 0x8427, 3, 2, "BASLUS-20147AAAA0001");
		card.Entry(1, 1, 0x8427, 3, 2, "BASLUS-99999");
		card.Entry(2, 0, 0x8427, 0, 0, ".");
		card.Entry(2, 1, 0x8427, 0, 0, "..");
		card.Entry(3, 0, 0x8497, 1500, 4, "0.SAV");
		card.Fill(4, 7);
		card.Fill(5, 8);
		card.Chain(0, 1);
		card.Chain(1, Last);
		card.Chain(2, 3);
		card.Chain(3, Last);
		card.Chain(4, 5);
		card.Chain(5, Last);
		return card;
	}

	TEST_F(NativeSavesTest, SavesComeOffACardOnce)
	{
		TestCard card = CardWithOneSave();
		const std::filesystem::path image = m_root / "card.ps2";
		const std::filesystem::path folder = m_root / "saves";
		ASSERT_TRUE(FileSystem::WriteBinaryFile(image.string().c_str(), card.m_image.data(), card.m_image.size()));
		AVPE::NativeSaveImport::ImportOnce(image, folder);
		const auto save = FileSystem::ReadBinaryFile((folder / "BASLUS-20147AAAA0001" / "0.SAV").string().c_str());
		ASSERT_TRUE(save.has_value());
		ASSERT_EQ(save->size(), 1500u);
		EXPECT_EQ((*save)[1023], 7);
		EXPECT_EQ((*save)[1024], 8);
		EXPECT_FALSE(std::filesystem::exists(folder / "BASLUS-99999"));

		std::filesystem::remove(folder / "BASLUS-20147AAAA0001" / "0.SAV");
		AVPE::NativeSaveImport::ImportOnce(image, folder);
		EXPECT_FALSE(std::filesystem::exists(folder / "BASLUS-20147AAAA0001" / "0.SAV"));
	}

	TEST_F(NativeSavesTest, NamedCardAddsOnlyNewProfiles)
	{
		TestCard card = CardWithOneSave();
		const std::filesystem::path image = m_root / "card.ps2";
		const std::filesystem::path folder = m_root / "saves";
		const std::filesystem::path save = folder / "BASLUS-20147AAAA0001" / "0.SAV";
		std::filesystem::create_directories(folder / "BASLUS-20147BBBB0002");
		ASSERT_TRUE(FileSystem::WriteBinaryFile(image.string().c_str(), card.m_image.data(), card.m_image.size()));
		EXPECT_TRUE(AVPE::NativeSaveImport::ImportCard(image, folder));
		EXPECT_EQ(std::filesystem::file_size(save), 1500u);
		EXPECT_TRUE(std::filesystem::exists(folder / "BASLUS-20147BBBB0002"));

		ASSERT_TRUE(FileSystem::WriteBinaryFile(save.string().c_str(), "x", 1));
		EXPECT_FALSE(AVPE::NativeSaveImport::ImportCard(image, folder));
		EXPECT_EQ(std::filesystem::file_size(save), 1u);
		EXPECT_FALSE(AVPE::NativeSaveImport::ImportCard(m_root / "none.ps2", folder));
	}

	TEST_F(NativeSavesTest, DamagedCardGivesNothing)
	{
		TestCard card = CardWithOneSave();
		card.Chain(4, 0x7FFFFFFF);
		EXPECT_FALSE(AVPE::NativeSaveImport::ReadCard(card.m_image).has_value());
		EXPECT_FALSE(AVPE::NativeSaveImport::ReadCard(std::vector<u8>(100, 0xFF)).has_value());
	}

	TEST(NativeSaveSearchTest, FindsTheFirstOfTheLongestRuns)
	{
		using AVPE::NativeSaveSearch::FindRun;
		using AVPE::NativeSaveSearch::Run;
		const std::vector<u16> words{1, 2, 9, 1, 2, 3, 9, 1, 2, 3, 8, /* next */ 1, 2, 3, 4, 5};
		EXPECT_EQ(FindRun(words, 11, 15, 0), (Run{.start = 3, .length = 3}));
		EXPECT_EQ(FindRun(words, 11, 2, 0), (Run{.start = 0, .length = 2}));
		EXPECT_EQ(FindRun(words, 11, 15, 3).length, 0);

		// A run ends where the next words begin.
		const std::vector<u16> same(12, 7);
		EXPECT_EQ(FindRun(same, 4, 8, 0), (Run{.start = 0, .length = 4}));
		EXPECT_EQ(FindRun(same, 0, 8, 0).length, 0);
	}

	TEST(NativeSaveSearchTest, FindsWhatLookingAtEachPlaceInTurnFinds)
	{
		using AVPE::NativeSaveSearch::Run;
		std::vector<u16> words(700);
		u32 random = 1;
		for (u16& word : words)
		{
			random = random * 1103515245 + 12345;
			word = static_cast<u16>((random >> 16) % 3);
		}
		for (u32 next = 0; next < 640; next += 7)
		{
			for (const s32 at_least_over : {0, 1, 5})
			{
				Run expected{.length = 0};
				for (u32 start = 0; start < next; start++)
				{
					s32 length = 0;
					while (length < 31 && start + length < next && words[start + length] == words[next + length])
						length++;
					if (length > std::max(expected.length, at_least_over))
						expected = {.start = start, .length = length};
				}
				EXPECT_EQ(AVPE::NativeSaveSearch::FindRun(words, next, 31, at_least_over), expected) << next;
			}
		}
	}

	TEST(NativeSaveSearchTest, KnowsAnObjectOfTheTreeFromOneThatIsGone)
	{
		std::vector<u32> words(0x400 / 4);
		const auto object = [&words](const u32 address, const u32 child, const u32 parent, const u32 next) {
			words[(address + 0x08) / 4] = child;
			words[(address + 0x0C) / 4] = parent;
			words[(address + 0x10) / 4] = next;
		};
		constexpr u32 Root = 0x40;
		object(Root, 0x80, 0, 0);
		object(0x80, 0, Root, 0xC0);
		object(0xC0, 0x100, Root, 0);
		object(0x100, 0, 0xC0, 0);
		// It left its parent's children and still names the parent.
		object(0x140, 0, 0xC0, 0);
		const std::span<const u8> memory(reinterpret_cast<const u8*>(words.data()), words.size() * 4);
		for (const u32 there : {0x80u, 0xC0u, 0x100u})
			EXPECT_TRUE(AVPE::NativeSaveSearch::IsInTree(memory, there, Root)) << there;
		for (const u32 gone : {0x140u, 0x180u, 0x7FFFFFF0u, Root})
			EXPECT_FALSE(AVPE::NativeSaveSearch::IsInTree(memory, gone, Root)) << gone;
	}

	TEST(NativeClockTest, WritesTwoDecimalDigitsInEachByte)
	{
		std::tm time{};
		time.tm_year = 126;
		time.tm_mon = 11;
		time.tm_mday = 23;
		time.tm_hour = 21;
		time.tm_min = 5;
		time.tm_sec = 59;
		EXPECT_EQ(AVPE::NativeClock::ClockOf(time), (std::array<u8, 8>{0, 0x59, 0x05, 0x21, 0, 0x23, 0x12, 0x26}));
	}
} // namespace
