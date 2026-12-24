// The files of the player's disc image, read as a PC reads files. Fork-local.

#include "AVPE/GameDiscFiles.h"

#include "CDVD/IsoFileFormats.h"
#include "CDVD/IsoReader.h"

#include "common/Console.h"
#include "common/Error.h"

#include <algorithm>
#include <vector>

namespace AVPE
{
	namespace
	{
		constexpr u32 SectorBytes = IsoReader::SECTOR_SIZE;
		// Sectors asked of the image at once; the asset cache asks for up to 1 MB.
		constexpr u32 LargestRun = 64;
		// Apart from the generations of an unpacked store, which count up from one.
		constexpr u64 FirstGeneration = u64{1} << 63;

		GameDiscFiles s_process_game_disc_files;
	} // namespace

	GameDiscFiles::GameDiscFiles() = default;
	GameDiscFiles::~GameDiscFiles() = default;

	bool GameDiscFiles::Open(const std::string& image)
	{
		if (m_image && m_name == image)
			return true;
		CloseLocked();
		if (image.empty())
			return false;
		auto opened = std::make_unique<InputIsoFile>();
		Error error;
		if (!opened->Open(image, &error))
		{
			Console.Error("The disc image cannot be read beside the drive: %s", error.GetDescription().c_str());
			return false;
		}
		m_image = std::move(opened);
		m_name = image;
		m_generation = std::max(m_generation + 1, FirstGeneration);
		return true;
	}

	std::optional<GameDiscFiles::File> GameDiscFiles::Find(const std::string& image, const std::string_view path)
	{
		std::lock_guard lock(m_mutex);
		if (!Open(image))
			return std::nullopt;
		IsoReader reader(m_image.get());
		if (!reader.Open())
			return std::nullopt;
		const std::optional<IsoReader::ISODirectoryEntry> entry = reader.LocateFile(path, nullptr);
		if (!entry || (entry->flags & IsoReader::ISODirectoryEntryFlag_Directory))
			return std::nullopt;
		return File{.lsn = entry->location_le, .size = entry->length_le, .generation = m_generation};
	}

	GameDiscFiles::Span GameDiscFiles::Sectors(const u64 offset, const size_t bytes)
	{
		const u32 skip = static_cast<u32>(offset % SectorBytes);
		return {
			.first_sector = static_cast<u32>(offset / SectorBytes),
			.sectors = static_cast<u32>((skip + bytes + SectorBytes - 1) / SectorBytes),
			.skip = skip,
		};
	}

	bool GameDiscFiles::Read(const File& file, const u64 offset, const std::span<u8> destination)
	{
		if (offset > file.size || destination.size() > file.size - offset)
			return false;
		std::lock_guard lock(m_mutex);
		if (!m_image || file.generation != m_generation)
			return false;

		size_t done = 0;
		std::vector<u8> run;
		while (done < destination.size())
		{
			const Span span = Sectors(offset + done, destination.size() - done);
			const u32 sectors = std::min(span.sectors, LargestRun);
			run.resize(static_cast<size_t>(sectors) * SectorBytes);
			if (!m_image->ReadUserData(run.data(), file.lsn + span.first_sector, sectors))
			{
				Console.Error("The disc image cannot be read at sector %u.", file.lsn + span.first_sector);
				return false;
			}
			const size_t count = std::min(run.size() - span.skip, destination.size() - done);
			std::copy_n(run.begin() + span.skip, count, destination.begin() + done);
			done += count;
		}
		return true;
	}

	void GameDiscFiles::CloseLocked()
	{
		m_image.reset();
		m_name.clear();
	}

	void GameDiscFiles::Close()
	{
		std::lock_guard lock(m_mutex);
		CloseLocked();
	}

	GameDiscFiles& GameDiscFiles::Process()
	{
		return s_process_game_disc_files;
	}
} // namespace AVPE
