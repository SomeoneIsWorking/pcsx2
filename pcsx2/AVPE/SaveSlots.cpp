// The saves of a profile: the game's own four, the quick save and the autosaves. Fork-local.

#include "AVPE/SaveSlots.h"

#include "AVPE/MissionHudModel.h"
#include "AVPE/NativeSaveFolder.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <functional>
#include <iterator>
#include <optional>

namespace AVPE
{
	namespace
	{
		constexpr u32 TitleLength = 0x80;
		// Of LevelList: the level's file, a bit, the mission's short name such as "M4", and its target time.
		constexpr u32 LevelStride = 0x10;
		constexpr u32 LevelShortNameOffset = 0x8;
		constexpr u32 LevelCount = 30;

		u32 FreeSlot(const std::vector<SaveSlots::Save>& saves)
		{
			for (u32 slot = SaveSlots::OfTheGame; slot < SaveSlots::All; slot++)
			{
				if (std::ranges::find(saves, slot, &SaveSlots::Save::slot) == saves.end())
					return slot;
			}
			return SaveSlots::All - 1;
		}
	} // namespace

	std::vector<SaveSlots::Save> SaveSlots::In(const NativeSaveFolder& folder, const std::string_view profile)
	{
		std::vector<Save> saves;
		if (profile.empty())
			return saves;
		const std::string directory = std::string(profile) + "/";
		for (const NativeSaveFolder::Entry& entry : folder.List(directory + "?.SAV"))
		{
			const u32 slot = static_cast<u32>(entry.name.front() - '0');
			if (entry.folder || slot >= All)
				continue;
			const std::vector<u8> start = folder.StartOf(directory + entry.name, TitleLength);
			const std::string title(start.begin(), std::ranges::find(start, u8{0}));
			if (!title.empty())
				saves.push_back({slot, title, WhenMade(title, entry.changed)});
		}
		return saves;
	}

	u32 SaveSlots::ForQuickSave(const std::vector<Save>& saves)
	{
		const auto quick = std::ranges::find_if(saves, &Save::IsQuick);
		return quick != saves.end() ? quick->slot : FreeSlot(saves);
	}

	u32 SaveSlots::ForAutosave(const std::vector<Save>& saves)
	{
		std::vector<Save> automatic;
		std::ranges::copy_if(saves, std::back_inserter(automatic), &Save::IsAutomatic);
		return automatic.size() < Autosaves ? FreeSlot(saves) : std::ranges::min_element(automatic, {}, &Save::made)->slot;
	}

	std::optional<SaveSlots::Level> SaveSlots::FindLevel(
		const NativeInputCallbacks::Access& read, const std::function<bool(const Level&)>& is_meant)
	{
		for (u32 entry = Symbol::LevelList; entry < Symbol::LevelList + LevelCount * LevelStride; entry += LevelStride)
		{
			u32 file = 0;
			u32 short_name = 0;
			if (!read.word(entry, &file) || !read.word(entry + LevelShortNameOffset, &short_name))
				return std::nullopt;
			Level level{.file = MissionHudModel::ReadText(read, file), .short_name = MissionHudModel::ReadText(read, short_name)};
			if (is_meant(level))
				return level;
		}
		return std::nullopt;
	}

	std::string SaveSlots::RunningLevel(const NativeInputCallbacks::Access& read)
	{
		u32 shell = 0;
		if (!read.word(Symbol::pThe__6CShell, &shell))
			return {};
		const std::string file = MissionHudModel::ReadText(read, shell);
		if (file.empty())
			return {};
		const std::optional<Level> running =
			FindLevel(read, [&file](const Level& level) { return std::ranges::equal(level.file, file, {}, ::tolower, ::tolower); });
		return running.has_value() ? running->short_name : std::string();
	}

	std::string SaveSlots::MissionName(const NativeInputCallbacks::Access& read)
	{
		const std::string name = RunningLevel(read);
		const std::string_view species = name.starts_with('M') ? "Marine " : name.starts_with('A') ? "Alien " :
		                                                                 name.starts_with('P')     ? "Predator " :
		                                                                                             "";
		// A tutorial's is "MT1".
		if (species.empty() || name.size() != 2 || name[1] < '1' || name[1] > '9')
			return {};
		return std::string(species) + name[1];
	}

	std::time_t SaveSlots::WhenMade(const std::string& title, const std::time_t otherwise)
	{
		std::tm date{};
		const size_t line = title.rfind('\n');
		if (line == std::string::npos ||
			std::sscanf(title.c_str() + line, "%d/%d/%d %d:%d:%d", &date.tm_year, &date.tm_mon, &date.tm_mday, &date.tm_hour, &date.tm_min, &date.tm_sec) != 6)
		{
			return otherwise;
		}
		date.tm_year -= 1900;
		date.tm_mon -= 1;
		date.tm_isdst = -1;
		const std::time_t made = std::mktime(&date);
		return made == -1 ? otherwise : made;
	}

	std::string SaveSlots::TitleOf(const std::string_view kind, const std::string_view mission, const std::tm& now)
	{
		std::array<char, 32> date{};
		std::strftime(date.data(), date.size(), "%Y/%m/%d %H:%M:%S", &now);
		std::string title(kind);
		if (!mission.empty())
			title.append("\n").append(mission);
		return title.append("\n").append(date.data());
	}

	void SaveSlots::Count(const NativeProfileName::Guest& guest, const u32 menu, const bool shown, const std::vector<Save>& saves)
	{
		m_rows.clear();
		m_next_row = 0;
		m_count = OfTheGame;
		u32 profile = 0;
		u32 vtable = 0;
		if (!guest.read.word(ProfileInstance, &profile) || !guest.read.is_address(profile) || !guest.read.word(menu, &vtable))
			return;
		if (shown && vtable == Symbol::__vt__13GLoadGameMenu && !saves.empty())
		{
			std::vector<Save> newest = saves;
			std::ranges::stable_sort(newest, std::ranges::greater{}, &Save::made);
			std::ranges::transform(newest, std::back_inserter(m_rows), &Save::slot);
			m_count = std::max(OfTheGame, saves.back().slot + 1);
		}
		guest.write(profile + CountOffset, m_count);
	}

	u32 SaveSlots::NextRow(const u32 given)
	{
		if (m_rows.empty())
			return given;
		return m_next_row < m_rows.size() ? m_rows[m_next_row++] : m_count;
	}

	SaveSlots& SaveSlots::Process()
	{
		static SaveSlots s_process_save_slots;
		return s_process_save_slots;
	}
} // namespace AVPE
