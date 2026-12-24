// Quick save and quick load, in a slot the game's own lists do not show. Fork-local.

#pragma once

#include "AVPE/EECallShuttle.h"
#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeInputCallbacks.h"
#include "AVPE/NativeMenuInput.h"
#include "AVPE/PresentedDisplay.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace AVPE
{
	// A profile has four saves, the files 0.SAV to 3.SAV. The game counts them by a field of its CProfile, so while that
	// says five its own functions list, write and load a fifth, and nothing else ever touches that one.
	class QuickSave final
	{
	public:
		static inline constexpr u32 Slot = 4;
		static inline constexpr u32 GameSlots = 4;

		static inline constexpr u32 ProfileInstance = Symbol::pThe__8CProfile;
		static inline constexpr u32 ShellInstance = Symbol::pThe__6CShell;
		static inline constexpr u32 HudInstance = Symbol::pThe__11GInGameMenu;
		static inline constexpr u32 DataSizeOffset = 0x1C;
		static inline constexpr u32 RevisionOffset = 0x20;
		static inline constexpr u32 SlotsOffset = 0x24;
		// Of a CProfileDef, the record at a save's start. The revision is written last, once all else is.
		static inline constexpr u32 DefProfileOffset = 0x100;
		static inline constexpr u32 DefRevisionOffset = 0x108;
		static inline constexpr u32 DefDataSizeOffset = 0x110;
		// CGameStats: set once the mission is won or lost. What GPauseHandler asks before it pauses.
		static inline constexpr u32 MissionOverAddress = Symbol::AvPGameStats + 5;
		static inline constexpr u32 HudBusyOffset = 0x290;

		using Read = NativeInputCallbacks::Access;

		// Guest state, on the CPU thread.
		static bool CanSave(const Read& read);
		static bool HasProfile(const Read& read);
		// Whether the listed fifth save is whole and this profile's.
		static bool IsListed(const Read& read);
		// The menus from which a load leaves nothing half done; the saves' own lists are not among them.
		static bool LoadsFrom(const NativeMenuInput::Result& menu, bool in_mission);

		enum class Outcome : u8
		{
			Pending,
			Done,
			Failed,
		};
		static std::vector<EECallShuttle::Request> SaveCalls(u32 profile, std::string_view title, std::atomic<Outcome>* outcome, const Read& read);
		static std::vector<EECallShuttle::Request> LoadCalls(u32 profile, u32 shell, std::atomic<Outcome>* outcome, const Read& read);

		// Host input thread.
		void Save();
		void Load();
		void Tick();
		// GS thread, into the current ImGui frame.
		void Render(const DisplayRect& display) const;

		static QuickSave& Process();

	private:
		using Clock = std::chrono::steady_clock;
		enum class Work : u8
		{
			None,
			Saving,
			Loading,
			// The loaded mission shows its briefing again, which the player has read.
			Briefing,
		};
		void Say(std::string message);
		void SkipBriefing();

		Work m_work = Work::None;
		Clock::time_point m_since;
		Clock::time_point m_last_press;
		std::atomic<Outcome> m_outcome{Outcome::Pending};

		mutable std::mutex m_mutex;
		std::string m_message;
		Clock::time_point m_said;
	};
} // namespace AVPE
