// The disc image's files, from a small image made here. Fork-local.

#include "AVPE/GameDiscFiles.h"
#include "AVPE/NativeAssetCache.h"

#include <gtest/gtest.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

namespace
{
	constexpr u32 RootSector = 20;
	constexpr u32 FolderSector = 21;
	constexpr u32 FileSector = 30;
	constexpr u32 FileSize = 200 * 2048 + 77;
	constexpr u32 LastSector = FileSector + 210;

	using Bytes = std::vector<u8>;

	u8 FileByte(const u64 offset)
	{
		return static_cast<u8>(offset * 7 + offset / 2048);
	}

	void PutEntry(u8* at, const std::string& name, const u32 lsn, const u32 size, const bool folder)
	{
		at[0] = static_cast<u8>(33 + name.size() + (name.size() % 2 == 0));
		std::memcpy(at + 2, &lsn, 4);
		std::memcpy(at + 10, &size, 4);
		at[25] = folder ? 2 : 0;
		at[32] = static_cast<u8>(name.size());
		std::memcpy(at + 33, name.data(), name.size());
	}

	// The user data of every sector, in blocks as this kind of image keeps them.
	Bytes Image(const u32 block, const u32 header)
	{
		Bytes data(static_cast<size_t>(LastSector) * 2048);
		u8* const volume = data.data() + 16 * 2048;
		volume[0] = 1;
		std::memcpy(volume + 1, "CD001", 5);
		volume[166] = 0;
		volume[167] = 8;
		PutEntry(volume + 156, std::string(1, '\0'), RootSector, 2048, true);
		PutEntry(data.data() + RootSector * 2048, "TBD", FolderSector, 2048, true);
		PutEntry(data.data() + FolderSector * 2048, "TBF.TBF;1", FileSector, FileSize, false);
		for (u32 i = 0; i < FileSize; i++)
			data[FileSector * 2048 + i] = FileByte(i);

		Bytes image(static_cast<size_t>(LastSector) * block, 0xEE);
		for (u32 sector = 0; sector < LastSector; sector++)
			std::memcpy(image.data() + sector * block + header, data.data() + sector * 2048, 2048);
		return image;
	}

	class GameDiscFilesTest : public testing::TestWithParam<std::pair<u32, u32>>
	{
	protected:
		void SetUp() override
		{
			const Bytes image = Image(GetParam().first, GetParam().second);
			m_path = std::filesystem::path(testing::TempDir()) / ("avpe_disc_" + std::to_string(GetParam().first) + ".bin");
			std::ofstream(m_path, std::ios::binary).write(reinterpret_cast<const char*>(image.data()), image.size());
		}
		void TearDown() override
		{
			AVPE::GameDiscFiles::Process().Close();
			std::filesystem::remove(m_path);
		}
		std::filesystem::path m_path;
	};
} // namespace

TEST_P(GameDiscFilesTest, FindsAFileByItsPathAndReadsAnyPartOfIt)
{
	AVPE::GameDiscFiles files;
	EXPECT_FALSE(files.Find(m_path.string(), "TBD/NONE.TBF"));
	EXPECT_FALSE(files.Find(m_path.string(), "TBD"));
	const auto file = files.Find(m_path.string(), "tbd/TBF.TBF");
	ASSERT_TRUE(file);
	EXPECT_EQ(file->size, FileSize);
	for (const auto& [offset, size] : std::vector<std::pair<u64, u32>>{{0, 1}, {2047, 2}, {5000, 150000}, {FileSize - 78, 78}, {0, FileSize}})
	{
		Bytes read(size);
		ASSERT_TRUE(files.Read(*file, offset, read));
		for (u32 i = 0; i < size; i++)
			ASSERT_EQ(read[i], FileByte(offset + i)) << offset << " + " << i;
	}
	Bytes past(2);
	EXPECT_FALSE(files.Read(*file, FileSize - 1, past));
}

TEST_P(GameDiscFilesTest, AFileOfAClosedImageIsNotRead)
{
	AVPE::GameDiscFiles files;
	const auto before = files.Find(m_path.string(), "TBD/TBF.TBF");
	ASSERT_TRUE(before);
	files.Close();
	Bytes read(16);
	EXPECT_FALSE(files.Read(*before, 0, read));
	const auto after = files.Find(m_path.string(), "TBD/TBF.TBF");
	ASSERT_TRUE(after);
	EXPECT_NE(after->generation, before->generation);
	EXPECT_FALSE(files.Read(*before, 0, read));
	EXPECT_TRUE(files.Read(*after, 0, read));
}

TEST_P(GameDiscFilesTest, TheAssetCacheServesItLikeAFileOfTheStore)
{
	const auto file = AVPE::GameDiscFiles::Process().Find(m_path.string(), "TBD/TBF.TBF");
	ASSERT_TRUE(file);
	const AVPE::NativeAssetStoreRecord record{.id = file->lsn, .generation = file->generation, .size = file->size, .disc_lsn = file->lsn};
	AVPE::NativeAssetCache cache;
	Bytes read(100000);
	for (int again = 0; again < 2; again++)
	{
		const auto result = cache.ReadAt(record, FileSize - 90000, read);
		EXPECT_EQ(result.disposition, AVPE::NativeAssetCacheReadDisposition::ShortRead) << result.error;
		ASSERT_EQ(result.bytes_read, 90000u);
		for (u32 i = 0; i < 90000; i++)
			ASSERT_EQ(read[i], FileByte(FileSize - 90000 + i));
	}
	EXPECT_GT(cache.Snapshot().hits, 0u);
}

INSTANTIATE_TEST_SUITE_P(Kinds, GameDiscFilesTest,
	testing::Values(std::pair{2048u, 0u}, std::pair{2352u, 24u}));
