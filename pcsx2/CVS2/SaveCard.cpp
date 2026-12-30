// The memory card file the game saves on. Fork-local.

#include "CVS2/SaveCard.h"

#include "Config.h"
#include "SIO/Memcard/MemoryCardFile.h"
#include "SIO/Memcard/MemoryCardFolder.h"

#include "common/Error.h"
#include "common/FileSystem.h"
#include "common/Path.h"

#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace CVS2
{
	namespace
	{
		constexpr s64 SizeOfCard = s64{8} * 1024 * FolderMemoryCard::ClusterSizeRaw;

		// Behind it, at 0x154: sizes in clusters, and how many the console hands out.
		constexpr u32 RestAt = 0x154;
		constexpr std::array<u32, 12> Rest{0x400, 0x100, 8, 0xffffffff, 0, 0, 0, 0x1f41, 0, 0, 0xffffffff, 0};

		// As the console's own formatting writes it on an 8 MB card.
		superblock FirstBlock()
		{
			superblock block;
			std::memset(&block, 0, sizeof(block));
			std::memcpy(block.magic, "Sony PS2 Memory Card Format ", sizeof(block.magic));
			std::memcpy(block.version, "1.2.0.0", 7);
			block.page_len = 0x200;
			block.pages_per_cluster = 2;
			block.pages_per_block = 0x10;
			block.unused = 0xff00;
			block.clusters_per_card = 0x2000;
			block.alloc_offset = 0x29;
			block.alloc_end = 0x1fc7;
			block.backup_block1 = 0x3ff;
			block.backup_block2 = 0x3fe;
			block.ifc_list[0] = 8;
			std::fill(std::begin(block.bad_block_list), std::end(block.bad_block_list), 0xffffffffu);
			block.card_type = 2;
			block.card_flags = 0x2b;
			return block;
		}

		// PCSX2 makes a card out of a folder; an empty folder gives an empty card.
		bool WriteEmpty(const std::string& path)
		{
			const std::string folder = path + ".folder";
			const std::string unfinished = path + ".new";
			FileSystem::RecursiveDeleteDirectory(folder.c_str());

			std::string bytes(FolderMemoryCard::BlockSize, '\xff');
			const superblock block = FirstBlock();
			std::memset(bytes.data(), 0, RestAt);
			std::memcpy(bytes.data(), &block, sizeof(block));
			std::memcpy(bytes.data() + RestAt, Rest.data(), sizeof(Rest));

			Error error;
			bool written = FileSystem::EnsureDirectoryExists(folder.c_str(), true, &error) &&
			               FileSystem::WriteBinaryFile(Path::Combine(folder, "_pcsx2_superblock").c_str(), bytes.data(), bytes.size());
			if (written)
			{
				Pcsx2Config::McdOptions options;
				options.Enabled = true;
				options.Type = MemoryCardType::Folder;
				const auto card = std::make_unique<FolderMemoryCard>();
				card->Open(folder, options, 0, false, {}, true);
				card->WriteToFile(unfinished);
				card->Close(false);
				written = FileSystem::GetPathFileSize(unfinished.c_str()) == SizeOfCard && FileMcd_IsMemoryCardFormatted(unfinished) &&
				          FileSystem::RenamePath(unfinished.c_str(), path.c_str(), &error);
			}
			FileSystem::RecursiveDeleteDirectory(folder.c_str());
			if (!written)
			{
				FileSystem::DeleteFilePath(unfinished.c_str());
				lucent::error("cvs2-saves", "could not write the memory card {}: {}", path, error.GetDescription());
			}
			return written;
		}

		// Never written by a console. PCSX2 itself keeps a count in the eight bytes at 0x210.
		bool IsBlank(const std::string& path)
		{
			const std::optional<std::vector<u8>> bytes = FileSystem::ReadBinaryFile(path.c_str());
			if (!bytes)
				return false;
			for (size_t at = 0; at < bytes->size(); ++at)
			{
				if ((*bytes)[at] != 0xff && (at < 0x210 || at >= 0x218))
					return false;
			}
			return true;
		}

		// `name` with a number, for a file that is not there yet.
		std::string FreePath(const char* const name)
		{
			for (int number = 1;; ++number)
			{
				std::string path = Path::Combine(EmuFolders::MemoryCards, std::string(name) + "-" + std::to_string(number) + ".ps2");
				if (!FileSystem::FileExists(path.c_str()))
					return path;
			}
		}
	} // namespace

	bool SaveCard::Prepare()
	{
		const std::string path = Path::Combine(EmuFolders::MemoryCards, FileName);
		if (FileMcd_IsMemoryCardFormatted(path))
			return true;
		if (FileSystem::FileExists(path.c_str()) && !IsBlank(path))
		{
			const std::string aside = FreePath("not-a-card");
			Error error;
			if (!FileSystem::RenamePath(path.c_str(), aside.c_str(), &error))
			{
				lucent::error("cvs2-saves", "{} is no memory card and could not be moved aside: {}", path, error.GetDescription());
				return false;
			}
			lucent::warn("cvs2-saves", "{} is no formatted memory card; kept as {}", path, aside);
		}
		if (!WriteEmpty(path))
			return false;
		lucent::info("cvs2-saves", "made an empty memory card: {}", path);
		return true;
	}

	void SaveCard::KeepUnreadable()
	{
		const std::string path = Path::Combine(EmuFolders::MemoryCards, FileName);
		const std::string copy = FreePath("unreadable");
		if (FileSystem::CopyFilePath(path.c_str(), copy.c_str(), false))
			lucent::warn("cvs2-saves", "the unreadable save is kept as {}", copy);
		else
			lucent::error("cvs2-saves", "could not copy {} to {}", path, copy);
	}
} // namespace CVS2
