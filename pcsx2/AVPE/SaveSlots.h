// The saves of a profile: the game's own four, the quick save and the autosaves. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeProfileName.h"

#include <ctime>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace AVPE
{
	class NativeSaveFolder;

	// A profile's saves are the files 0.SAV to 3.SAV. The game counts them by a field of its CProfile, so while that says more
	// its own functions list, write and load more. The Load Game menu shows all there are, the newest first, and the Save Game
	// menu the four places.
	class SaveSlots final
	{
	public:
		static inline constexpr u32 OfTheGame = 4;
		static inline constexpr u32 Autosaves = 3;
		// And the quick save.
		static inline constexpr u32 All = OfTheGame + Autosaves + 1;

		static inline constexpr u32 ProfileInstance = Symbol::pThe__8CProfile;
		static inline constexpr u32 CountOffset = 0x24;

		// What a save's title starts with tells which kind it is, for the player and here.
		static inline constexpr std::string_view QuickSaveTitle = "Quick save";
		static inline constexpr std::string_view AutosaveTitle = "Autosave";

		struct Save
		{
			u32 slot = 0;
			std::string title;
			std::time_t made = 0;

			bool IsExtra() const { return slot >= OfTheGame; }
			bool IsQuick() const { return IsExtra() && title.starts_with(QuickSaveTitle); }
			bool IsAutomatic() const { return IsExtra() && !IsQuick(); }
		};

		// CPU thread: those in a profile's folder, by slot. A slot without a title is free.
		static std::vector<Save> In(const NativeSaveFolder& folder, std::string_view profile);
		// The one there is, or a free one.
		static u32 ForQuickSave(const std::vector<Save>& saves);
		// A free one, until there are as many as there may be; then the oldest of them.
		static u32 ForAutosave(const std::vector<Save>& saves);

		struct Level
		{
			std::string file;
			std::string short_name; // "M4", "A1", "P2", and "MT1" for a tutorial
		};
		// Of the game's own list, the first that is meant.
		static std::optional<Level> FindLevel(const NativeInputCallbacks::Access& read, const std::function<bool(const Level&)>& is_meant);
		// The short name of the level that runs; empty in the menus.
		static std::string RunningLevel(const NativeInputCallbacks::Access& read);

		// "Marine 1" for "M01/background.tbd"; empty for a tutorial. The numbers in the names of the files are not the missions'.
		static std::string MissionName(const NativeInputCallbacks::Access& read);
		// The date in a title, or else the other: a copied file may have a new date of its own.
		static std::time_t WhenMade(const std::string& title, std::time_t otherwise);
		// As the game's own titles are, with the kind in place of the profile.
		static std::string TitleOf(std::string_view kind, std::string_view mission, const std::tm& now);

		// The load menu showing or hiding itself (a1), and one of its rows activated; the menu is in a0.
		static inline constexpr u32 DisplayPc = Symbol::Display__13GLoadGameMenuFb;
		static inline constexpr u32 ActivatedPc = Symbol::ItemActivated__13GLoadGameMenuFP9GMenuItem;
		// In Display, before the menu asks for the name of the save numbered $s0, which it does until there is none.
		static inline constexpr u32 RowPc = DisplayPc + 0x128;
		static bool ShouldInstrumentEePc(const u32 pc) { return pc == DisplayPc || pc == ActivatedPc || pc == RowPc; }
		// EE thread, before the menu reads the list. The Save Game menu is a load menu too, by class.
		void Count(const NativeProfileName::Guest& guest, u32 menu, bool shown, const std::vector<Save>& saves);
		// The save for the menu's next row, or the one past the last; given is the menu's own choice.
		u32 NextRow(u32 given);

		static SaveSlots& Process();

	private:
		// Slots in the order of the rows; empty to leave the menu as it is.
		std::vector<u32> m_rows;
		size_t m_next_row = 0;
		u32 m_count = OfTheGame;
	};
} // namespace AVPE
