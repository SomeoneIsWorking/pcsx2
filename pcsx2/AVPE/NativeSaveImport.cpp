// Takes the game's saves out of a memory card image. Fork-local.

#include "AVPE/NativeSaveImport.h"

#include "common/FileSystem.h"

#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <map>
#include <string_view>

namespace AVPE::NativeSaveImport
{
	namespace
	{
		constexpr std::string_view Magic = "Sony PS2 Memory Card Format ";
		constexpr std::string_view TitleFolder = "BASLUS-20147";
		constexpr u32 PageData = 512;
		constexpr u32 PageSize = PageData + 16;
		constexpr u32 PagesPerCluster = 2;
		constexpr u32 ClusterData = PageData * PagesPerCluster;
		constexpr u32 WordsPerCluster = ClusterData / sizeof(u32);
		constexpr u32 InUse = 0x80000000;
		constexpr u32 LastCluster = 0x7FFFFFFF;
		constexpr u16 UsedMode = 0x8000;
		constexpr u16 FolderMode = 0x20;
		constexpr u32 LargestFile = 8 * 1024 * 1024;

		struct Item
		{
			u16 mode = 0;
			u32 length = 0;
			u32 cluster = 0;
			std::string name;
		};

		class Card
		{
		public:
			explicit Card(const std::span<const u8> image)
				: m_image(image)
			{
			}

			bool IsCard() const
			{
				const u32 clusters = Word(0, 0x30);
				return m_image.size() >= PageSize && std::memcmp(m_image.data(), Magic.data(), Magic.size()) == 0 &&
				       m_image.size() == static_cast<size_t>(clusters) * PagesPerCluster * PageSize;
			}

			std::optional<std::vector<Item>> Folder(const u32 cluster, const u32 count) const
			{
				const std::optional<std::vector<u8>> bytes = Data(cluster, count * PageData);
				if (!bytes.has_value())
					return std::nullopt;
				std::vector<Item> items;
				for (size_t page = 0; page + PageData <= bytes->size(); page += PageData)
				{
					Item item;
					std::memcpy(&item.mode, bytes->data() + page, sizeof(item.mode));
					std::memcpy(&item.length, bytes->data() + page + 0x04, sizeof(item.length));
					std::memcpy(&item.cluster, bytes->data() + page + 0x10, sizeof(item.cluster));
					std::array<char, 33> name{};
					std::memcpy(name.data(), bytes->data() + page + 0x40, name.size() - 1);
					item.name = name.data();
					if ((item.mode & UsedMode) != 0 && item.name != "." && item.name != "..")
						items.push_back(std::move(item));
				}
				return items;
			}

			std::optional<std::vector<Item>> Root() const
			{
				const u32 cluster = Word(0, 0x3C);
				// A folder's first entry is itself, with the count of its entries.
				const std::optional<std::vector<u8>> first = Data(cluster, PageData);
				if (!first.has_value())
					return std::nullopt;
				u32 count = 0;
				std::memcpy(&count, first->data() + 0x04, sizeof(count));
				return Folder(cluster, count);
			}

			std::optional<std::vector<u8>> Data(u32 cluster, const u32 length) const
			{
				if (length > LargestFile)
					return std::nullopt;
				std::vector<u8> bytes;
				const u32 first_data = Word(0, 0x34);
				while (bytes.size() < length)
				{
					const size_t start = (static_cast<size_t>(first_data) + cluster) * PagesPerCluster * PageSize;
					if (cluster >= Word(0, 0x30) || start + PagesPerCluster * PageSize > m_image.size())
						return std::nullopt;
					for (u32 page = 0; page < PagesPerCluster; page++)
					{
						const auto from = m_image.begin() + static_cast<std::ptrdiff_t>(start + page * PageSize);
						bytes.insert(bytes.end(), from, from + PageData);
					}
					const u32 indirect = Word(0x50 / sizeof(u32) + cluster / WordsPerCluster / WordsPerCluster);
					const u32 fat = Word(indirect * WordsPerCluster + cluster / WordsPerCluster % WordsPerCluster);
					const u32 next = Word(fat * WordsPerCluster + cluster % WordsPerCluster);
					if (bytes.size() < length && ((next & InUse) == 0 || (next & ~InUse) == LastCluster))
						return std::nullopt;
					cluster = next & ~InUse;
				}
				bytes.resize(length);
				return bytes;
			}

		private:
			// Of the card's data, without what stands beside each page.
			u32 Word(const u64 index) const
			{
				const u64 byte = index * sizeof(u32);
				return Word(byte / PageData, static_cast<u32>(byte % PageData));
			}

			u32 Word(const u64 page, const u32 offset) const
			{
				u32 word = 0;
				const u64 start = page * PageSize + offset;
				if (start + sizeof(word) <= m_image.size())
					std::memcpy(&word, m_image.data() + start, sizeof(word));
				return word;
			}

			std::span<const u8> m_image;
		};

		bool IsPlainName(const std::string& name)
		{
			return !name.empty() && name != ".." && name.find_first_of("/\\:") == std::string::npos;
		}

		// The folder with all of the files, or no folder.
		template <typename Place>
		bool WriteWhole(const std::filesystem::path& folder, const std::vector<File>& files, const Place& place)
		{
			std::error_code error;
			const std::filesystem::path unfinished = folder.string() + ".new";
			std::filesystem::create_directories(unfinished, error);
			if (error)
				return false;
			for (const File& file : files)
			{
				const std::filesystem::path path = unfinished / place(file);
				std::filesystem::create_directories(path.parent_path(), error);
				if (!FileSystem::WriteBinaryFile(path.string().c_str(), file.bytes.data(), file.bytes.size()))
					return false;
			}
			std::filesystem::rename(unfinished, folder, error);
			return !error;
		}
	} // namespace

	std::optional<std::vector<File>> ReadCard(const std::span<const u8> image)
	{
		const Card card(image);
		if (!card.IsCard())
			return std::nullopt;
		const std::optional<std::vector<Item>> root = card.Root();
		if (!root.has_value())
			return std::nullopt;
		std::vector<File> files;
		for (const Item& folder : *root)
		{
			if ((folder.mode & FolderMode) == 0 || !folder.name.starts_with(TitleFolder) || !IsPlainName(folder.name))
				continue;
			const std::optional<std::vector<Item>> items = card.Folder(folder.cluster, folder.length);
			if (!items.has_value())
				return std::nullopt;
			for (const Item& item : *items)
			{
				if ((item.mode & FolderMode) != 0 || !IsPlainName(item.name))
					continue;
				std::optional<std::vector<u8>> bytes = card.Data(item.cluster, item.length);
				if (!bytes.has_value())
					return std::nullopt;
				files.push_back({folder.name, item.name, std::move(*bytes)});
			}
		}
		return files;
	}

	void ImportOnce(const std::filesystem::path& card, const std::filesystem::path& folder)
	{
		std::error_code error;
		if (std::filesystem::exists(folder, error))
			return;
		std::vector<File> files;
		if (const std::optional<std::vector<u8>> image = FileSystem::ReadBinaryFile(card.string().c_str()))
		{
			// A card no game ever wrote to is all ones.
			const bool blank = std::ranges::all_of(*image, [](const u8 byte) { return byte == 0xFF; });
			std::optional<std::vector<File>> held = ReadCard(*image);
			if (!held.has_value() && !blank)
			{
				// Tried again at the next start, until the game makes the folder.
				lucent::error("avpe-saves", "the saves on {} cannot be read; the card is left as it is", card.string());
				return;
			}
			if (held.has_value())
				files = std::move(*held);
		}
		if (!WriteWhole(folder, files, [](const File& file) { return std::filesystem::path(file.folder) / file.name; }))
			lucent::error("avpe-saves", "could not write the saves folder {}", folder.string());
		else if (!files.empty())
			lucent::info("avpe-saves", "took {} files over from {}", files.size(), card.string());
	}

	bool ImportCard(const std::filesystem::path& card, const std::filesystem::path& folder)
	{
		const std::optional<std::vector<u8>> image = FileSystem::ReadBinaryFile(card.string().c_str());
		const std::optional<std::vector<File>> held = image.has_value() ? ReadCard(*image) : std::nullopt;
		if (!held.has_value() || held->empty())
		{
			lucent::error("avpe-saves", "{} is not a memory card with saves of this game", card.string());
			return false;
		}
		std::map<std::string, std::vector<File>> profiles;
		for (const File& file : *held)
			profiles[file.folder].push_back(file);
		bool all = true;
		for (const auto& [name, files] : profiles)
		{
			std::error_code error;
			if (std::filesystem::exists(folder / name, error))
			{
				lucent::error("avpe-saves", "{} is there already and stays as it is", (folder / name).string());
				all = false;
			}
			else if (!WriteWhole(folder / name, files, [](const File& file) { return std::filesystem::path(file.name); }))
			{
				lucent::error("avpe-saves", "could not write {}", (folder / name).string());
				all = false;
			}
			else
				lucent::info("avpe-saves", "took {} files over into {}", files.size(), (folder / name).string());
		}
		return all;
	}
} // namespace AVPE::NativeSaveImport
