// The files of the player's disc image, read as a PC reads files. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>

class InputIsoFile;

namespace AVPE
{
	// Reads the image itself, beside the emulated drive and without its timing.
	class GameDiscFiles final
	{
	public:
		struct File
		{
			u32 lsn = 0;
			u32 size = 0;
			// Tells this image's files from those of one opened before it.
			u64 generation = 0;
		};

		GameDiscFiles();
		~GameDiscFiles();
		GameDiscFiles(const GameDiscFiles&) = delete;
		GameDiscFiles& operator=(const GameDiscFiles&) = delete;

		// A path from the disc's root, '/' between its parts, in any case and without the version.
		std::optional<File> Find(const std::string& image, std::string_view path);
		// False when any byte of it cannot be read.
		bool Read(const File& file, u64 offset, std::span<u8> destination);
		void Close();

		// The sectors that hold these bytes, and how much of the first one comes before them.
		struct Span
		{
			u32 first_sector = 0;
			u32 sectors = 0;
			u32 skip = 0;
		};
		static Span Sectors(u64 offset, size_t bytes);

		static GameDiscFiles& Process();

	private:
		bool Open(const std::string& image);
		void CloseLocked();

		std::mutex m_mutex;
		std::unique_ptr<InputIsoFile> m_image;
		std::string m_name;
		u64 m_generation = 0;
	};
} // namespace AVPE
