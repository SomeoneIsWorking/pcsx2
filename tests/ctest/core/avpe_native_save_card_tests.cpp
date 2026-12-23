#include "pcsx2/AVPE/NativeSaveCard.h"

#include "common/FileSystem.h"

#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <string>

namespace
{
	constexpr size_t Page = 528;

	template <typename T>
	T Get(const std::vector<u8>& card, const size_t page, const size_t offset)
	{
		T value;
		std::memcpy(&value, card.data() + page * Page + offset, sizeof(T));
		return value;
	}

	// The values are read from a card the game formatted itself.
	TEST(NativeSaveCardTest, MatchesTheCardTheGameFormats)
	{
		const std::vector<u8> card = AVPE::NativeSaveCard::BuildFormatted(1798013977); // 2026-12-23 08:19:37 UTC
		ASSERT_EQ(card.size(), 8650752u);
		EXPECT_EQ(Get<u32>(card, 0, 0x34), 41u);
		const u8 superblock_ecc[16] = {
			0x07, 0x34, 0x4b, 0x77, 0x7f, 0x7f, 0x25, 0x71, 0x0e, 0x77, 0x7f, 0x7f, 0, 0, 0, 0};
		EXPECT_EQ(std::memcmp(card.data() + 512, superblock_ecc, 16), 0);
		const u8 indirect_ecc[3] = {0x25, 0x1c, 0x63};
		EXPECT_EQ(std::memcmp(card.data() + 16 * Page + 512, indirect_ecc, 3), 0);
		EXPECT_EQ(Get<u32>(card, 18, 0), 0xFFFFFFFFu);
		EXPECT_EQ(Get<u32>(card, 18, 4), 0x7FFFFFFFu);
		EXPECT_EQ(Get<u32>(card, 81, 508), 0x7FFFFFFFu);
		EXPECT_EQ(Get<u16>(card, 82, 0), 0x8427);
		EXPECT_EQ(Get<u16>(card, 83, 0), 0xA426);
		EXPECT_EQ(Get<u8>(card, 82, 0x0B), 17); // the card keeps Japan's hour
		EXPECT_EQ(Get<u32>(card, 84, 0), 0xFFFFFFFFu);
	}

	TEST(NativeSaveCardTest, OnlyAMissingOrBlankCardIsWritten)
	{
		const std::string path = (std::filesystem::path(testing::TempDir()) / "avpe-save-card.ps2").string();
		std::filesystem::remove(path);
		ASSERT_TRUE(AVPE::NativeSaveCard::Prepare(path));
		EXPECT_EQ(std::filesystem::file_size(path), 8650752u);

		const std::vector<u8> blank(1024, 0xFF);
		ASSERT_TRUE(FileSystem::WriteBinaryFile(path.c_str(), blank.data(), blank.size()));
		ASSERT_TRUE(AVPE::NativeSaveCard::Prepare(path));
		EXPECT_EQ(std::filesystem::file_size(path), 8650752u);

		std::vector<u8> used = blank;
		used[700] = 0;
		ASSERT_TRUE(FileSystem::WriteBinaryFile(path.c_str(), used.data(), used.size()));
		ASSERT_TRUE(AVPE::NativeSaveCard::Prepare(path));
		EXPECT_EQ(std::filesystem::file_size(path), 1024u);
		std::filesystem::remove(path);
	}
} // namespace
