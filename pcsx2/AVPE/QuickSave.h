// Quick save, quick load and autosaves, by the game's own functions. Fork-local.

#pragma once

#include "AVPE/EECallShuttle.h"
#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeInputCallbacks.h"
#include "AVPE/NativeMenuInput.h"
#include "AVPE/PresentedDisplay.h"
#include "AVPE/SaveSlots.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace AVPE
{
	class QuickSave final
	{
	public:
		// Of the game's own time, which stands still in menus.
		static inline constexpr float AutosaveInterval = 300.0f;

		static inline constexpr u32 ProfileInstance = SaveSlots::ProfileInstance;
		static inline constexpr u32 ShellInstance = Symbol::pThe__6CShell;
		static inline constexpr u32 HudInstance = Symbol::pThe__11GInGameMenu;
		static inline constexpr u32 DataSizeOffset = 0x1C;
		static inline constexpr u32 RevisionOffset = 0x20;
		// Of a CProfileDef, the record at a save's start. The revision is written last, once all else is.
		static inline constexpr u32 DefPathOffset = 0x80;
		static inline constexpr u32 DefProfileOffset = 0x100;
		static inline constexpr u32 DefRevisionOffset = 0x108;
		static inline constexpr u32 DefDataSizeOffset = 0x110;
		// CGameStats: set once the mission is won.
		static inline constexpr u32 MissionWonAddress = Symbol::AvPGameStats + 4;
		// Set once the mission is won or lost. What GPauseHandler asks before it pauses.
		static inline constexpr u32 MissionOverAddress = Symbol::AvPGameStats + 5;
		static inline constexpr u32 HudBusyOffset = 0x290;

		using Read = NativeInputCallbacks::Access;

		// Guest state, on the CPU thread.
		static bool CanSave(const Read& read);
		static bool HasProfile(const Read& read);
		// Whether the listed save is whole and this profile's.
		static bool IsListed(const Read& read, u32 slot);
		// Of the profile in use.
		static std::vector<SaveSlots::Save> SavesOfProfile(const Read& read);
		// The menus from which a load leaves nothing half done; the saves' own lists are not among them.
		static bool LoadsFrom(const NativeMenuInput::Result& menu, bool in_mission, bool won);

		// What a load asked for after a win does next: the game notes the win once the player has gone on from its message.
		enum class AfterWin : u8
		{
			Wait,
			GoOn,
			Load,
		};
		static AfterWin StepAfterWin(const NativeMenuInput::Result& menu);

		enum class Outcome : u8
		{
			Pending,
			Done,
			Failed,
		};
		static std::vector<EECallShuttle::Request> SaveCalls(
			u32 profile, u32 slot, std::string_view title, std::atomic<Outcome>* outcome, const Read& read);
		static std::vector<EECallShuttle::Request> LoadCalls(
			u32 profile, u32 slot, u32 shell, std::atomic<Outcome>* outcome, const Read& read);

		// Time played since the last save or load.
		class PlayedTime final
		{
		public:
			// The mission's object and the game's time; true once it is time to save.
			bool Step(u32 mission, float game_time);
			void Restart() { m_played = 0.0f; }

		private:
			// Seconds; more is no frame.
			static inline constexpr float LongestStep = 5.0f;

			u32 m_mission = 0;
			float m_last = 0.0f;
			float m_played = 0.0f;
		};

		void EnableAutosaves(bool enabled) { m_autosaves.store(enabled, std::memory_order_relaxed); }
		bool HasAutosaves() const { return m_autosaves.load(std::memory_order_relaxed); }

		// EE thread, once a frame.
		void ObserveFrame(const Read& read);
		// Host input thread.
		void Save();
		void Load();
		void Tick();
		// Also until a loaded mission is past its briefing.
		bool IsBusy() const { return m_work != Work::None; }
		// Since the start; autosaves do not count.
		struct Tally
		{
			u32 saved = 0;
			u32 loaded = 0;
			u32 failed = 0;
		};
		const Tally& Finished() const { return m_finished; }
		// GS thread, into the current ImGui frame.
		void Render(const DisplayRect& display) const;

		static QuickSave& Process();

	private:
		using Clock = std::chrono::steady_clock;
		enum class Work : u8
		{
			None,
			Saving,
			Autosaving,
			Loading,
			// The loaded mission shows its briefing again, which the player has read.
			Briefing,
			// A load that waits until the win before it is saved.
			NotingWin,
		};
		bool Queue(Work work);
		void AutosaveWhenDue();
		void Say(std::string message);
		void SkipBriefing();
		void LoadOnceWinIsNoted();

		Work m_work = Work::None;
		Tally m_finished;
		Clock::time_point m_since;
		Clock::time_point m_last_press;
		std::atomic<Outcome> m_outcome{Outcome::Pending};
		std::atomic_bool m_autosaves{true};
		std::atomic_bool m_autosave_due{false};
		Clock::time_point m_last_try;
		// CPU thread.
		PlayedTime m_played;

		mutable std::mutex m_mutex;
		std::string m_message;
		Clock::time_point m_said;
	};
} // namespace AVPE
