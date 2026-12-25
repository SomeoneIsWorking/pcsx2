// The game's saves as ordinary files, answered as its memory card library would. Fork-local.

#include "AVPE/NativeSaveFolder.h"

#include "common/Error.h"
#include "common/FileSystem.h"

#include <lucent/log.h>

#include <algorithm>
#include <chrono>
#include <utility>

namespace AVPE
{
	namespace
	{
		namespace fs = std::filesystem;

		// Far more than any save holds.
		constexpr size_t LargestFile = 8 * 1024 * 1024;

		bool Matches(const std::string_view pattern, const std::string_view name)
		{
			if (pattern.empty())
				return name.empty();
			if (pattern.front() == '*')
				return Matches(pattern.substr(1), name) || (!name.empty() && Matches(pattern, name.substr(1)));
			return !name.empty() && (pattern.front() == '?' || pattern.front() == name.front()) && Matches(pattern.substr(1), name.substr(1));
		}

		std::time_t ChangedAt(const fs::directory_entry& entry)
		{
			std::error_code error;
			const fs::file_time_type changed = entry.last_write_time(error);
			if (error)
				return 0;
			const auto ago = fs::file_time_type::clock::now() - changed;
			return std::chrono::system_clock::to_time_t(
				std::chrono::system_clock::now() - std::chrono::duration_cast<std::chrono::system_clock::duration>(ago));
		}
	} // namespace

	NativeSaveFolder::NativeSaveFolder(fs::path root)
		: m_root(std::move(root))
	{
	}

	std::optional<fs::path> NativeSaveFolder::PathOf(const std::string_view name) const
	{
		fs::path path = m_root;
		size_t start = 0;
		while (start <= name.size())
		{
			const size_t end = std::min(name.find('/', start), name.size());
			const std::string_view part = name.substr(start, end - start);
			start = end + 1;
			if (part.empty() || part == ".")
				continue;
			// A card has no way out of its root, and neither has this.
			if (part == ".." || part.find_first_of("\\:") != std::string_view::npos)
				return std::nullopt;
			path /= fs::path(part);
		}
		return path;
	}

	NativeSaveFolder::OpenFile* NativeSaveFolder::Find(const s32 file)
	{
		if (file < 0 || static_cast<size_t>(file) >= m_open.size() || !m_open[file].has_value())
			return nullptr;
		return &*m_open[file];
	}

	s32 NativeSaveFolder::Open(const std::string_view name, const u32 mode)
	{
		const std::optional<fs::path> path = PathOf(name);
		std::error_code error;
		if (!path.has_value() || fs::is_directory(*path, error))
			return NoEntry;
		const auto free = std::ranges::find_if(m_open, [](const auto& file) { return !file.has_value(); });
		if (free == m_open.end())
			return TooManyOpen;
		OpenFile file{.path = *path, .writable = (mode & OpenForWriting) != 0};
		if ((mode & OpenAnew) != 0)
		{
			if (!fs::is_directory(path->parent_path(), error))
				return NoEntry;
		}
		else
		{
			std::optional<std::vector<u8>> held = FileSystem::ReadBinaryFile(path->string().c_str());
			if (!held.has_value())
				return NoEntry;
			file.bytes = std::move(*held);
		}
		*free = std::move(file);
		return static_cast<s32>(free - m_open.begin());
	}

	std::function<s32()> NativeSaveFolder::Release(const s32 file, Change change)
	{
		OpenFile* const open = Find(file);
		if (open == nullptr)
			return [] { return s32{Denied}; };
		OpenFile done = std::move(*open);
		m_open[file].reset();
		if (!done.writable)
			return [] { return 0; };
		return [done = std::move(done), change = std::move(change)]() mutable -> s32 {
			if (change)
				change(done.bytes);
			const std::string path = done.path.string();
			const std::string unfinished = path + ".new";
			Error error;
			if (!FileSystem::WriteBinaryFile(unfinished.c_str(), done.bytes.data(), done.bytes.size()) ||
				!FileSystem::RenamePath(unfinished.c_str(), path.c_str(), &error))
			{
				lucent::error("avpe-saves", "could not write {}: {}", path, error.GetDescription());
				return Denied;
			}
			return 0;
		};
	}

	s32 NativeSaveFolder::Read(const s32 file, const std::span<u8> bytes)
	{
		OpenFile* const open = Find(file);
		if (open == nullptr)
			return Denied;
		const size_t count = std::min(bytes.size(), open->bytes.size() - std::min(open->place, open->bytes.size()));
		std::copy_n(open->bytes.begin() + static_cast<std::ptrdiff_t>(open->place), count, bytes.begin());
		open->place += count;
		return static_cast<s32>(count);
	}

	s32 NativeSaveFolder::Write(const s32 file, const std::span<const u8> bytes)
	{
		OpenFile* const open = Find(file);
		if (open == nullptr || !open->writable || open->place + bytes.size() > LargestFile)
			return Denied;
		open->bytes.resize(std::max(open->bytes.size(), open->place + bytes.size()));
		std::ranges::copy(bytes, open->bytes.begin() + static_cast<std::ptrdiff_t>(open->place));
		open->place += bytes.size();
		return static_cast<s32>(bytes.size());
	}

	s32 NativeSaveFolder::Seek(const s32 file, const s32 offset, const u32 origin)
	{
		OpenFile* const open = Find(file);
		if (open == nullptr)
			return Denied;
		const s64 from = origin == 0 ? 0 : static_cast<s64>(origin == 1 ? open->place : open->bytes.size());
		open->place = static_cast<size_t>(std::clamp<s64>(from + offset, 0, static_cast<s64>(open->bytes.size())));
		return static_cast<s32>(open->place);
	}

	s32 NativeSaveFolder::MakeFolder(const std::string_view name)
	{
		const std::optional<fs::path> path = PathOf(name);
		std::error_code error;
		// The library says the same of a folder that is there already.
		return path.has_value() && fs::create_directories(*path, error) ? 0 : NoEntry;
	}

	s32 NativeSaveFolder::Delete(const std::string_view name)
	{
		const std::optional<fs::path> path = PathOf(name);
		std::error_code error;
		if (!path.has_value() || *path == m_root || !fs::exists(*path, error))
			return NoEntry;
		if (fs::is_directory(*path, error) && !fs::is_empty(*path, error))
			return NotEmpty;
		return fs::remove(*path, error) ? 0 : Denied;
	}

	std::vector<u8> NativeSaveFolder::StartOf(const std::string_view name, const size_t size) const
	{
		const std::optional<fs::path> path = PathOf(name);
		std::vector<u8> bytes;
		if (!path.has_value())
			return bytes;
		const auto file = FileSystem::OpenManagedCFile(path->string().c_str(), "rb");
		if (!file)
			return bytes;
		bytes.resize(size);
		bytes.resize(std::fread(bytes.data(), 1, size, file.get()));
		return bytes;
	}

	std::vector<NativeSaveFolder::Entry> NativeSaveFolder::List(const std::string_view pattern) const
	{
		const size_t slash = pattern.rfind('/');
		const std::string_view last = slash == std::string_view::npos ? pattern : pattern.substr(slash + 1);
		const std::optional<fs::path> folder = PathOf(slash == std::string_view::npos ? std::string_view{} : pattern.substr(0, slash));
		std::vector<Entry> entries;
		std::error_code error;
		if (!folder.has_value())
			return entries;
		for (fs::directory_iterator item(*folder, error), end; !error && item != end; item.increment(error))
		{
			const std::string name = item->path().filename().string();
			if (!Matches(last, name))
				continue;
			std::error_code ignored;
			const bool is_folder = item->is_directory(ignored);
			entries.push_back({.name = name, .folder = is_folder, .size = is_folder ? 0 : static_cast<u32>(item->file_size(ignored)), .changed = ChangedAt(*item)});
		}
		std::ranges::sort(entries, {}, &Entry::name);
		return entries;
	}
} // namespace AVPE
