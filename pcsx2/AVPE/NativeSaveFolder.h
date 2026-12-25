// The game's saves as ordinary files, answered as its memory card library would. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <array>
#include <ctime>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace AVPE
{
	class NativeSaveFolder
	{
	public:
		// What the library's calls give back when they fail (sceMcRes...).
		enum Failure : s8
		{
			NoEntry = -4,
			Denied = -5,
			NotEmpty = -6,
			TooManyOpen = -7,
		};
		static inline constexpr u32 OpenForWriting = 0x2;
		static inline constexpr u32 OpenAnew = 0x200;

		struct Entry
		{
			std::string name;
			bool folder = false;
			u32 size = 0;
			std::time_t changed = 0;
		};

		explicit NativeSaveFolder(std::filesystem::path root);

		// The file's number, from 0.
		s32 Open(std::string_view name, u32 mode);
		// What was written replaces the file only here, in one step.
		s32 Close(s32 file) { return Release(file, {})(); }
		// The same in two steps: the file is no longer open, and what this returns writes it, from any thread, after `change`
		// had its bytes.
		using Change = std::function<void(std::vector<u8>&)>;
		std::function<s32()> Release(s32 file, Change change);
		s32 Read(s32 file, std::span<u8> bytes);
		s32 Write(s32 file, std::span<const u8> bytes);
		s32 Seek(s32 file, s32 offset, u32 origin);
		s32 MakeFolder(std::string_view name);
		s32 Delete(std::string_view name);
		// Sorted by name; the last part may hold * and ?.
		std::vector<Entry> List(std::string_view pattern) const;
		// Up to so many bytes of a file, without opening it for the game; empty when there is none.
		std::vector<u8> StartOf(std::string_view name, size_t size) const;

	private:
		struct OpenFile
		{
			std::filesystem::path path;
			std::vector<u8> bytes;
			size_t place = 0;
			bool writable = false;
		};

		std::optional<std::filesystem::path> PathOf(std::string_view name) const;
		OpenFile* Find(s32 file);

		std::filesystem::path m_root;
		std::array<std::optional<OpenFile>, 8> m_open;
	};
} // namespace AVPE
