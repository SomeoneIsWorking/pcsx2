// Runs the game's loads at the PC's speed. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "common/Pcsx2Defs.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <optional>

namespace AVPE
{
	// The game's loads are mostly work for its processor, which is held to the PS2's speed.
	// While it runs neither a frame of its own nor a film there is nothing to keep time for.
	class LoadPace final
	{
	public:
		// Fields of the TV's 60 a second without either. A frame is two, a slow one a few more.
		static inline constexpr u32 QuietFields = 10;

		// Where the game sets out to load a save, to write one or to list them. Fields need not go by to tell.
		static inline constexpr std::array WorkPcs{
			Symbol::LoadGame__8CProfileFi,
			Symbol::SaveGame__8CProfileFPCcPCcii,
			Symbol::DeleteGame__8CProfileFi,
			Symbol::BuildGameList__8CProfileFv,
			Symbol::LoadProfile__8CProfileFi,
			Symbol::SaveProfile__8CProfileFv,
			Symbol::DeleteProfile__8CProfileFi,
			Symbol::BuildProfileList__8CProfileFv,
		};
		static constexpr bool IsWorkPc(const u32 pc) { return std::ranges::find(WorkPcs, pc) != WorkPcs.end(); }

		// The player's program only: the control tests measure loads at the guest's own speed.
		void Enable() { m_enabled.store(true, std::memory_order_relaxed); }

		// A level is loaded, and its objects made, in one call. The briefing waits for the player in the middle of it.
		static inline constexpr u32 LevelPc = Symbol::ShellLoadLevel__6CShellFPCc;
		static inline constexpr u32 LevelEndPc = Symbol::CShell_ShellLoadLevel_exit;
		static inline constexpr u32 BriefingWaitPc = Symbol::GExitMissionGoalsButton_ct_wait_loop;
		// Fields without that wait's loop, which runs many times in each.
		static inline constexpr u32 QuietFieldsAfterBriefing = 2;

		// The start keeps the console's first picture up for five seconds. Where it asks whether they are over: the time in
		// f0, the end in f20. The PC has shown nothing of the kind.
		static inline constexpr u32 StartWaitPc = Symbol::GForceDelay_Create_wait_check;

		static constexpr bool ShouldInstrumentEePc(const u32 pc)
		{
			return pc == LevelPc || pc == LevelEndPc || pc == BriefingWaitPc || pc == StartWaitPc || IsWorkPc(pc);
		}
		void ObserveEeExecution(u32 pc);

		// EE thread: the game ran a frame. Those it runs to turn the loading sign keep no time.
		void Frame();
		// EE thread: a film's picture was decoded.
		void Beat();
		// CPU thread: what comes now is work, not play, so do not wait to find out.
		void Hurry() { m_quiet = m_patience; }
		// CPU thread, once a field: whether to run without a limit, when that changes.
		std::optional<bool> Field();
		bool IsFast() const { return m_fast; }

		// From power-on to the first film or menu the game itself shows nothing.
		bool IsStarting() const { return m_enabled.load(std::memory_order_relaxed) && !m_started.load(std::memory_order_relaxed); }
		// GS thread, into the current ImGui frame.
		void RenderSign(float width, float height);
		// Any thread: the picture says so itself, or the game shows something.
		bool HasPicture() const { return m_has_picture.load(std::memory_order_relaxed); }

		static LoadPace& Process();

	private:
		std::atomic_bool m_has_picture{false};
		void Rest(u32 patience);

		std::atomic_bool m_enabled{false};
		std::atomic_bool m_started{false};
		u32 m_quiet = QuietFields;
		u32 m_patience = QuietFields;
		bool m_level = false;
		bool m_fast = false;
	};
} // namespace AVPE
