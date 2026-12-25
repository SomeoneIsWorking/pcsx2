#include "pcsx2/AVPE/GuestSymbols.h"
#include "pcsx2/AVPE/MissionSave.h"
#include "pcsx2/AVPE/NativeClock.h"
#include "pcsx2/AVPE/NativeSaveCalls.h"
#include "pcsx2/AVPE/NativeSaveFolder.h"
#include "pcsx2/AVPE/NativeSaveImport.h"
#include "pcsx2/AVPE/SavePacking.h"

#include "common/FileSystem.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#ifndef _WIN32
#include <sys/stat.h>
#endif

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

	TEST_F(NativeSavesTest, GameGoesOnWhileItsFilesAreWritten)
	{
		constexpr u32 Name = 0x100;
		constexpr u32 Result = 0x200;
		constexpr u32 Bytes = 0x300;
		NativeSaveCalls calls;
		calls.Use(m_root);
		std::filesystem::create_directories(m_root / "GAME");
		const auto call = [&](const u32 function, const NativeSaveCalls::Arguments& arguments) {
			calls.Answer(function, arguments, Guest);
			calls.Answer(Symbol::sceMcSync, {0, 0, Result}, Guest);
			return static_cast<s32>(Word(Result));
		};
		const auto save = [&](const std::string& name, const std::string& text) {
			Text(Name, name);
			const s32 file = call(Symbol::sceMcOpen, {0, 0, Name, WriteAnew});
			Text(Bytes, text);
			EXPECT_EQ(call(Symbol::sceMcWrite, {static_cast<u32>(file), Bytes, static_cast<u32>(text.size())}), static_cast<s32>(text.size()));
			return call(Symbol::sceMcClose, {static_cast<u32>(file)});
		};
		const auto held = [&](const char* const name) { return FileSystem::ReadFileToString((m_root / "GAME" / name).string().c_str()); };

		calls.WriteBeside(true);
#ifndef _WIN32
		// A disk that takes its time: writing here waits until somebody reads.
		const std::string slow = (m_root / "GAME" / "RECORD.new").string();
		ASSERT_EQ(mkfifo(slow.c_str(), 0600), 0);
#endif
		EXPECT_EQ(save("/GAME/RECORD", "profile"), 0);
		EXPECT_EQ(save("/GAME/0.SAV", "mission"), 0);
#ifndef _WIN32
		EXPECT_FALSE(calls.Written().has_value());
		EXPECT_FALSE(held("0.SAV").has_value());
		std::ifstream reader(slow, std::ios::binary);
		EXPECT_EQ(std::string(std::istreambuf_iterator<char>(reader), {}), "profile");
#endif
		calls.Folder();
		EXPECT_EQ(calls.Written(), true);
		EXPECT_EQ(held("0.SAV"), "mission");

		// One that cannot be written is told, whatever comes after it.
		std::filesystem::create_directories(m_root / "GAME" / "1.SAV.new");
		calls.WriteBeside(true);
		EXPECT_EQ(save("/GAME/1.SAV", "lost"), 0);
		EXPECT_EQ(save("/GAME/2.SAV", "kept"), 0);
		calls.Folder();
		EXPECT_EQ(calls.Written(), false);
		EXPECT_EQ(held("2.SAV"), "kept");

		// Where the game waits for its file, what was closed before is written first.
		calls.WriteBeside(true);
		EXPECT_EQ(save("/GAME/2.SAV", "older"), 0);
		calls.WriteBeside(false);
		EXPECT_EQ(save("/GAME/2.SAV", "newer"), 0);
		EXPECT_EQ(held("2.SAV"), "newer");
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

	// As CBWJCompressor::DecompressCore does.
	std::vector<u16> Unpack(const std::vector<u16>& stream)
	{
		std::vector<u16> words;
		for (size_t at = 1; at < stream.size();)
		{
			const u16 control = stream[at++];
			for (u32 bit = 0x8000; bit != 0 && at < stream.size(); bit >>= 1)
			{
				const u16 token = stream[at++];
				if ((control & bit) == 0)
				{
					words.push_back(token);
					continue;
				}
				if (token == 0)
				{
					EXPECT_EQ(at, stream.size());
					return words;
				}
				const size_t from = words.size() - (token >> 5);
				EXPECT_LE(token & 31u, token >> 5);
				for (u32 index = 0; index < (token & 31u); index++)
					words.push_back(words[from + index]);
			}
		}
		ADD_FAILURE() << "no end";
		return words;
	}

	TEST(SavePackingTest, WhatIsPackedUnpacksToTheSame)
	{
		u32 random = 1;
		const auto next_random = [&random](const u32 below) {
			random = random * 1103515245 + 12345;
			return (random >> 16) % below;
		};
		for (u32 round = 0; round < 60; round++)
		{
			// Few different words, or long runs of one, or mostly new ones; and every rest of sixteen tokens.
			const u32 kinds = std::array{2u, 5u, 300u, 30000u}[round % 4];
			std::vector<u16> words(round < 20 ? round : 5000 + round);
			for (size_t at = 0; at < words.size(); at++)
				words[at] = round % 3 == 0 && at > 0 && next_random(20) != 0 ? words[at - 1] : static_cast<u16>(next_random(kinds));
			const std::vector<u16> stream = AVPE::SavePacking::Pack(words);
			EXPECT_EQ(stream.front(), 0x07FF);
			EXPECT_EQ(Unpack(stream), words) << round;
			if (kinds < 300)
				EXPECT_LT(stream.size(), words.size() + 20);
		}
	}

	class MissionSaveTest : public testing::Test
	{
	protected:
		static constexpr u32 Top = 0x10000;
		static constexpr u32 Inner = 0x11000;
		static constexpr u32 Unsaved = 0x12000;
		static constexpr u32 SavedClass = 0x13000;
		static constexpr u32 UnsavedClass = 0x13100;
		static constexpr u32 Fields = 0x13200;
		static constexpr u32 Vtable = 0x13300;
		static constexpr u32 Table = 0x13400;
		static constexpr u32 Row = 0x13500;
		static constexpr u32 Entry = 0x13600;
		static constexpr u32 Known = 0x14000;

		MissionSaveTest()
			: memory(0x400000)
		{
			Put(Symbol::TheFirstObject + 0x08, Top);
			Object(Top, Inner, Symbol::TheFirstObject, 0, 0x00010003, SavedClass, 0);
			Object(Inner, 0, Top, Unsaved, 0x00010004, SavedClass, 0x55);
			Object(Unsaved, 0, Top, 0, 0x00010005, UnsavedClass, 0);
			Put(SavedClass, 0xC1A55);
			Put(SavedClass + 0x14, 0x08000000);
			Put(SavedClass + 0x1C, Fields);
			Put(UnsavedClass + 0x14, 0x04000000);
			// A number, a pointer, two pointers and what has a description.
			Field(0, 0xF1, 2, 1, 0x40);
			Field(1, 0xF2, 4, 7, 0x44);
			Field(2, 0xF3, 8, 9, 0x48);
			Field(3, 0xF4, 4, 6, 0x50);
			Put(Symbol::pSymbolTable__16CTbdFixupManager, Table);
			Put(Table + 4, Row);
			Put(Row, Entry);
			Put(Entry, Known);
			Put(Entry + 4, 0xCE);
			Put(Known + 4, 0xDE);
			Put(Symbol::tGameTime__10CGameTimer, 0x42);
		}

		void Put(const u32 address, const u32 value) { std::memcpy(memory.data() + address, &value, sizeof(value)); }
		void Object(const u32 object, const u32 child, const u32 parent, const u32 next, const u32 handle, const u32 of_class, const u32 identity)
		{
			Put(object, Vtable);
			Put(object + 0x08, child);
			Put(object + 0x0C, parent);
			Put(object + 0x10, next);
			Put(object + 0x18, handle);
			Put(object + 0x1C, identity);
			Put(object + 0x24, of_class);
			Put(Symbol::TheHandleArray__7GObject + (handle & 0xFFFF) * 4, object);
		}
		void Field(const u32 index, const u32 name, const u32 size, const u32 kind, const u32 offset)
		{
			Put(Fields + index * 12, name);
			Put(Fields + index * 12 + 4, size | (kind << 16));
			Put(Fields + index * 12 + 8, offset);
		}
		std::vector<u32> Written()
		{
			const std::vector<u8> bytes = AVPE::MissionSave::Write(memory);
			std::vector<u32> words(bytes.size() / 4);
			std::memcpy(words.data(), bytes.data(), bytes.size());
			return words;
		}

		std::vector<u8> memory;
	};

	TEST_F(MissionSaveTest, HoldsTheObjectsWithWhatIsInThemAndTheirFields)
	{
		Put(Top + 0x1C, 0x77);
		Put(Top + 0x40, 0x12345678);
		Put(Top + 0x44, Inner);
		Put(Top + 0x48, Known);
		Put(Top + 0x4C, 0x15000);
		Put(Top + 0x50, Known);
		const std::vector<u32> words = Written();
		ASSERT_GT(words.size(), 0x802u);
		EXPECT_EQ(words[0], 0x42u);
		// The handles 3 and 4 are of objects that are saved, 5 is not.
		EXPECT_EQ(words[1], 0x18u);
		EXPECT_EQ(words[0x801], 0x42u);
		const std::vector<u32> objects(words.begin() + 0x802, words.end());
		const std::vector<u32> expected{
			0x7FEA419D, 0xC1A55, 0x77, 0x00010003,
			/**/ 0xBADF00DE, 0xC1A55, 0x55, 0x00010004, 0xBADF00DE, 0, 0, 0,
			/**/ 0, 0xF2, 0x08000004, 0, 0xF3, 0x08000008, 0, 0, 0xF4, 0x10000004, 0,
			0xBADF00DE, 0, 0, 0,
			// An object by its identity, one of the level's by its key, and one that is gone.
			0x12345678, 0xF2, 0x04000004, 0x55, 0xF3, 0x08000008, 0xCE, 0, 0xF4, 0x10000004, 0xDE,
			0x7FEA419D, 0, 0, 0, 0, 0};
		EXPECT_EQ(objects, expected);
	}

	TEST_F(MissionSaveTest, GivesAnIdentityToEachSavedObjectWithoutOne)
	{
		using AVPE::MissionSave::Word;
		Put(Inner + 0x1C, 0);
		const std::vector<Word> given{{Top + 0x1C, 0x11111111}, {Inner + 0x1C, 0x11111112}, {Symbol::newlabel_999, 0x11111113}, {Symbol::init_1000, 1}};
		EXPECT_EQ(AVPE::MissionSave::MissingIdentities(memory), given);
		for (const Word& word : given)
			Put(word.address, word.value);
		EXPECT_TRUE(AVPE::MissionSave::MissingIdentities(memory).empty());
		Put(Inner + 0x1C, 0);
		EXPECT_EQ(AVPE::MissionSave::MissingIdentities(memory).front(), (Word{Inner + 0x1C, 0x11111113}));
	}

	TEST_F(MissionSaveTest, EveryAlarmButTheFirstRefersToIt)
	{
		Put(Vtable + 0x3C, Symbol::SaveEx__6GAlarmFR15CLoadSaveBuffer);
		Put(Symbol::ActivateAlarmCount__6GAlarm, 3);
		std::vector<u32> words = Written();
		words.resize(words.size() - 6);
		EXPECT_EQ(std::vector<u32>(words.end() - 7, words.end()), (std::vector<u32>{0, 0, 3, 0, 0, 0, 1}));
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
