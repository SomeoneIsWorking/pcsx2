// The product's own save card, ready before the game first looks at it. Fork-local.

#include "AVPE/NativeSaveCard.h"

#include "SIO/Memcard/MemoryCardFile.h"
#include "SIO/Memcard/MemoryCardFolder.h"

#include "common/Error.h"
#include "common/FileSystem.h"

#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>
#include <utility>

namespace AVPE::NativeSaveCard
{
	namespace
	{
		constexpr u32 PageData = 512;
		constexpr u32 PageSpare = 16;
		constexpr u32 PageSize = PageData + PageSpare;
		constexpr u32 PagesPerCluster = 2;
		constexpr u32 PagesPerBlock = 16;
		constexpr u32 ClusterData = PageData * PagesPerCluster;
		constexpr u32 ClusterCount = 8192;
		constexpr u32 IndirectFatCluster = 8;
		constexpr u32 FirstFatCluster = 9;
		constexpr u32 FatClusters = 32;
		constexpr u32 FirstDataCluster = FirstFatCluster + FatClusters;
		constexpr u32 LastDataCluster = 8135;
		constexpr u32 AllocatableClusters = 8001;
		constexpr u32 BackupBlock1 = 1023;
		constexpr u32 BackupBlock2 = 1022;
		constexpr u32 FreeCluster = 0x7FFFFFFF;
		constexpr u32 EndOfChain = 0xFFFFFFFF;
		constexpr std::string_view Magic = "Sony PS2 Memory Card Format 1.2.0.0";
		// In use, a folder, written whole, read/write/execute; the parent entry is also hidden.
		constexpr u16 RootMode = 0x8427;
		constexpr u16 ParentMode = 0xA426;

		class Image
		{
		public:
			Image()
				: m_bytes(static_cast<size_t>(ClusterCount) * PagesPerCluster * PageSize, 0xFF)
			{
			}

			// Writes one cluster and the checksums of its pages.
			void WriteCluster(const u32 cluster, const std::span<const u8> data)
			{
				for (u32 page = 0; page < PagesPerCluster; page++)
				{
					u8* const target = m_bytes.data() + (static_cast<size_t>(cluster) * PagesPerCluster + page) * PageSize;
					std::memcpy(target, data.data() + page * PageData, PageData);
					std::memset(target + PageData, 0, PageSpare);
					for (u32 part = 0; part < 4; part++)
						FolderMemoryCard::CalculateECC(target + PageData + part * 3, target + part * 128);
				}
			}

			std::vector<u8> Take() { return std::move(m_bytes); }

		private:
			std::vector<u8> m_bytes;
		};

		template <typename T>
		void Put(const std::span<u8> bytes, const u32 offset, const T value)
		{
			std::memcpy(bytes.data() + offset, &value, sizeof(T));
		}

		void PutSuperblock(const std::span<u8> bytes)
		{
			std::ranges::fill(bytes.subspan(0, 0x184), u8{0});
			std::memcpy(bytes.data(), Magic.data(), Magic.size());
			Put<u16>(bytes, 0x28, PageData);
			Put<u16>(bytes, 0x2A, PagesPerCluster);
			Put<u16>(bytes, 0x2C, PagesPerBlock);
			Put<u16>(bytes, 0x2E, 0xFF00);
			Put<u32>(bytes, 0x30, ClusterCount);
			Put<u32>(bytes, 0x34, FirstDataCluster);
			Put<u32>(bytes, 0x38, LastDataCluster);
			Put<u32>(bytes, 0x40, BackupBlock1);
			Put<u32>(bytes, 0x44, BackupBlock2);
			Put<u32>(bytes, 0x50, IndirectFatCluster);
			std::ranges::fill(bytes.subspan(0xD0, 0x80), u8{0xFF}); // no bad blocks
			Put<u8>(bytes, 0x150, 2); // a PS2 card
			Put<u8>(bytes, 0x151, 0x2B); // with checksums; erased bits read as ones
			Put<u32>(bytes, 0x154, ClusterData);
			Put<u32>(bytes, 0x158, ClusterData / sizeof(u32));
			Put<u32>(bytes, 0x15C, PagesPerBlock / PagesPerCluster);
			Put<u32>(bytes, 0x160, 0xFFFFFFFF);
			Put<u32>(bytes, 0x170, AllocatableClusters);
			Put<u32>(bytes, 0x17C, 0xFFFFFFFF);
		}

		// The card's clock is Japan's: {pad, second, minute, hour, day, month, year}.
		std::array<u8, 8> CardTime(const std::time_t time)
		{
			const std::time_t japan = time + 9 * 60 * 60;
			std::tm parts{};
#ifdef _WIN32
			gmtime_s(&parts, &japan);
#else
			gmtime_r(&japan, &parts);
#endif
			const u16 year = static_cast<u16>(parts.tm_year + 1900);
			return {0, static_cast<u8>(parts.tm_sec), static_cast<u8>(parts.tm_min), static_cast<u8>(parts.tm_hour),
				static_cast<u8>(parts.tm_mday), static_cast<u8>(parts.tm_mon + 1), static_cast<u8>(year),
				static_cast<u8>(year >> 8)};
		}

		void PutFolderEntry(const std::span<u8> page, const u16 mode, const u32 length, const std::string_view name,
			const std::array<u8, 8>& time)
		{
			std::ranges::fill(page, u8{0});
			Put(page, 0x00, mode);
			Put(page, 0x04, length);
			Put(page, 0x08, time);
			Put(page, 0x18, time);
			std::memcpy(page.data() + 0x40, name.data(), name.size());
		}

		// A card file PCSX2 created and no game ever wrote to.
		bool IsBlank(const std::string& path)
		{
			const std::optional<std::vector<u8>> held = FileSystem::ReadBinaryFile(path.c_str());
			return held.has_value() && std::ranges::all_of(*held, [](const u8 byte) { return byte == 0xFF; });
		}
	} // namespace

	std::vector<u8> BuildFormatted(const std::time_t created)
	{
		Image image;
		std::vector<u8> cluster(ClusterData, 0xFF);
		PutSuperblock(cluster);
		image.WriteCluster(0, cluster);

		std::ranges::fill(cluster, u8{0xFF});
		for (u32 index = 0; index < FatClusters; index++)
			Put<u32>(cluster, index * sizeof(u32), FirstFatCluster + index);
		image.WriteCluster(IndirectFatCluster, cluster);

		for (u32 fat = 0; fat < FatClusters; fat++)
		{
			for (u32 entry = 0; entry < ClusterData / sizeof(u32); entry++)
				Put<u32>(cluster, entry * sizeof(u32), fat == 0 && entry == 0 ? EndOfChain : FreeCluster);
			image.WriteCluster(FirstFatCluster + fat, cluster);
		}

		const std::array<u8, 8> time = CardTime(created);
		PutFolderEntry(std::span(cluster).first(PageData), RootMode, 2, ".", time);
		PutFolderEntry(std::span(cluster).last(PageData), ParentMode, 0, "..", time);
		image.WriteCluster(FirstDataCluster, cluster);
		return image.Take();
	}

	bool Prepare(const std::string& path)
	{
		if (FileSystem::FileExists(path.c_str()) && !IsBlank(path))
			return true;
		const std::vector<u8> card = BuildFormatted(std::time(nullptr));
		Error error;
		const std::string unfinished = path + ".new";
		if (!FileSystem::WriteBinaryFile(unfinished.c_str(), card.data(), card.size()) ||
			!FileSystem::RenamePath(unfinished.c_str(), path.c_str(), &error))
		{
			lucent::error("avpe-saves", "could not create the save file {}: {}", path, error.GetDescription());
			return false;
		}
		lucent::info("avpe-saves", "created the save file {}", path);
		return true;
	}
} // namespace AVPE::NativeSaveCard
