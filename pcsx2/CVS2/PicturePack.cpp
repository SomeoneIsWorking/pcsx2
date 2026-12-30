// The new drawings of the fighters' pictures. Fork-local.

#include "CVS2/PicturePack.h"

#include "common/FileSystem.h"

#include <fmt/format.h>

#include <cstring>
#include <string_view>

namespace CVS2
{
	namespace
	{
		// The file, all little endian: a header, the sets, the shades of each, the entries of all sets, the drawings.
		struct Header
		{
			char name[8];
			u32 version;
			u32 scale;
			u32 sets;
			u32 pictures;
		};
		static_assert(sizeof(Header) == 24);

		struct Set
		{
			u32 pictures_at;
			u32 palettes_at;
			u32 first;
			u32 count;
		};
		static_assert(sizeof(Set) == 16);

		struct Entry
		{
			u32 number; // rising within a set
			s16 left;
			s16 top;
			u16 width;
			u16 height;
			u32 palettes;
			u64 offset;
		};
		static_assert(sizeof(Entry) == 24);

		constexpr char Name[8] = {'C', 'V', 'S', '2', 'P', 'I', 'C', 'T'};
		constexpr u32 Version = 2;
		constexpr u32 LargestScale = 8;
		// So that no texture is larger than every graphics card takes.
		constexpr u32 LargestSide = 1024;

		template <typename T>
		T Read(const std::span<const u8> file, const size_t offset)
		{
			T value;
			std::memcpy(&value, file.data() + offset, sizeof(value));
			return value;
		}

		size_t SetAt(const u32 index)
		{
			return sizeof(Header) + index * sizeof(Set);
		}

		constexpr size_t ShadesOfSet = PicturePack::Shades * sizeof(PicturePack::Shade);

		size_t ShadesAt(const u32 sets, const u32 index)
		{
			return SetAt(sets) + index * ShadesOfSet;
		}

		size_t EntryAt(const u32 sets, const u32 index)
		{
			return ShadesAt(sets, sets) + index * sizeof(Entry);
		}

		size_t BytesOf(const Entry& entry, const u32 scale)
		{
			return static_cast<size_t>(entry.width) * scale * entry.height * scale;
		}
	} // namespace

	PicturePack::~PicturePack()
	{
		Close();
	}

	void PicturePack::Close()
	{
		if (!m_file.empty())
			FileSystem::UnmapFile(m_file);
		m_file = {};
		m_sets = 0;
		m_pictures = 0;
		m_scale = 1;
	}

	std::optional<std::string> PicturePack::Open(const std::string& path)
	{
		Close();
		m_file = FileSystem::MapBinaryFileForRead(path.c_str());
		const auto refuse = [this, &path](const std::string_view why) {
			Close();
			return fmt::format("{}: {}", path, why);
		};
		if (m_file.empty())
			return refuse("cannot be read");
		if (m_file.size() < sizeof(Header))
			return refuse("is no file of pictures");
		const Header header = Read<Header>(m_file, 0);
		if (std::memcmp(header.name, Name, sizeof(Name)) != 0)
			return refuse("is no file of pictures");
		if (header.version != Version)
			return refuse(fmt::format("has version {}, not {}", header.version, Version));
		if (header.scale == 0 || header.scale > LargestScale)
			return refuse(fmt::format("is {} times as large", header.scale));
		if (static_cast<u64>(header.sets) * (sizeof(Set) + ShadesOfSet) + static_cast<u64>(header.pictures) * sizeof(Entry) > m_file.size() - sizeof(Header))
			return refuse("breaks off");
		for (u32 index = 0; index < header.sets; index++)
		{
			const Set set = Read<Set>(m_file, SetAt(index));
			if (set.first > header.pictures || header.pictures - set.first < set.count)
				return refuse("has a set of pictures that are not there");
		}
		for (u32 index = 0; index < header.pictures; index++)
		{
			const Entry entry = Read<Entry>(m_file, EntryAt(header.sets, index));
			if (entry.width == 0 || entry.height == 0 || entry.width > LargestSide || entry.height > LargestSide)
				return refuse("has a picture of no size of the game's");
			if (entry.offset > m_file.size() || m_file.size() - entry.offset < BytesOf(entry, header.scale))
				return refuse("breaks off");
		}
		m_sets = header.sets;
		m_pictures = header.pictures;
		m_scale = header.scale;
		return std::nullopt;
	}

	std::optional<u32> PicturePack::Find(const u32 pictures_at, const u32 palettes_at, const u32 number) const
	{
		for (u32 index = 0; index < m_sets; index++)
		{
			const Set set = Read<Set>(m_file, SetAt(index));
			if (set.pictures_at != pictures_at || set.palettes_at != palettes_at)
				continue;
			u32 first = set.first;
			u32 end = set.first + set.count;
			while (first < end)
			{
				const u32 middle = first + (end - first) / 2;
				const u32 found = Read<Entry>(m_file, EntryAt(m_sets, middle)).number;
				if (found == number)
					return middle;
				if (found < number)
					first = middle + 1;
				else
					end = middle;
			}
			return std::nullopt;
		}
		return std::nullopt;
	}

	std::optional<PicturePack::Picture> PicturePack::At(const u32 entry) const
	{
		if (entry >= m_pictures)
			return std::nullopt;
		for (u32 index = 0; index < m_sets; index++)
		{
			const Set set = Read<Set>(m_file, SetAt(index));
			if (entry < set.first || entry - set.first >= set.count)
				continue;
			const Entry found = Read<Entry>(m_file, EntryAt(m_sets, entry));
			const std::span<const Shade, Shades> shades(reinterpret_cast<const Shade*>(m_file.data() + ShadesAt(m_sets, index)), Shades);
			return Picture{found.left, found.top, found.width, found.height, found.palettes, m_scale, shades, m_file.subspan(found.offset, BytesOf(found, m_scale))};
		}
		return std::nullopt;
	}
} // namespace CVS2
