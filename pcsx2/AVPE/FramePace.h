// How many frames a second the game runs. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "common/Pcsx2Defs.h"

#include <atomic>

namespace AVPE
{
	// The game holds a frame back until two fields of the TV's 60 a second are over, then waits for the next field.
	// Without the first wait it runs at 60. Its rules then keep their 30 turns a second, for rates of fire and much else
	// come out in whole frames; what is only seen or heard, the camera and the pointer have their turn in every frame.
	class FramePace final
	{
	public:
		// Where the game asks whether the frame has lasted long enough, with the time that passed in f2
		// and the one to reach in f20.
		static inline constexpr u32 WaitPc = Symbol::CRendAPI_EndFrame_wait_check;
		static inline constexpr u32 TimePassedRegister = 2;
		static inline constexpr u32 TimeToReachRegister = 20;

		// Where the game gives an object its turn: the object in s0, its Process in t9.
		static inline constexpr u32 ObjectPc = Symbol::GObject_EngineProcess_call;
		// Where that turn is over. The game counts down the time an object asked to be left alone by the same clock.
		static inline constexpr u32 ObjectDonePc = Symbol::GObject_EngineProcess_call_ret;
		// Does nothing, in place of the Process of an object that has no turn.
		static inline constexpr u32 NoTurn = Symbol::ProcessTimeslice__6CMoverFv;

		static constexpr bool ShouldInstrumentEePc(const u32 pc) { return pc == WaitPc || pc == ObjectPc || pc == ObjectDonePc; }

		// The game's clock as its objects read it: seconds since their last turn, in play and in a pause too.
		struct Clock
		{
			float play = 0.0f;
			float pause = 0.0f;
		};

		// Whether this Process has its turn in every frame.
		static bool IsSmooth(u32 process);

		// Any thread; the next frame follows it.
		void RunAtSixty(const bool sixty) { m_sixty.store(sixty, std::memory_order_relaxed); }
		bool IsSixty() const { return m_sixty.load(std::memory_order_relaxed); }

		// For a run that has to repeat itself whatever the PC's speed: the PC counts as fast enough.
		void IgnoreHost() { m_ignores_host.store(true, std::memory_order_relaxed); }

		// EE thread. At WaitPc: what to wait for in place of the game's time.
		float TimeToReach(float game) const;

		// The graphics card, and what of the picture could be left out for it.
		struct Card
		{
			// The part of the time it works.
			float load = 0.0f;
			int looks = 0;
		};

		// At ObjectPc, the first object after the game's clock, which has gone on by this, the PC's by host_seconds.
		void BeginFrame(const Clock& passed, double host_seconds, const Card& card);
		// Whether the last turn came late.
		bool IsLate() const { return m_host.IsLate(); }
		// How many looks to leave out.
		int LooksLeftOut() const { return m_host.LooksLeftOut(); }
		// Whether the rules have their turn in this frame.
		bool IsTurn() const { return m_turn; }
		// How far the way from the last turn to the next has gone, from 0 to 1.
		float PartOfTurn() const;
		// What the clock shows such an object.
		const Clock& ClockFor(const bool smooth) const { return smooth ? m_frame : m_since_turn; }

		static FramePace& Process();

	private:
		// Whether this PC keeps up. While it does not, the game takes more fields for a frame, as it does on a busy console, and
		// so does not slow down. Where the graphics card is what is slow, extra looks go before any frame does.
		// A shorter frame, then a look, is tried again after a while, a longer one each time that fails.
		class Host
		{
		public:
			void AddFrame(double seconds) { m_turn_seconds += seconds; }
			// The turn that the frames since the last call were for took this long in the game.
			void EndTurn(float game_seconds, int fewest_fields, const Card& card);
			int Fields() const { return m_fields; }
			bool IsLate() const { return m_late; }
			int LooksLeftOut() const { return m_looks_left_out; }

		private:
			static inline constexpr double ShortestRest = 20.0;
			static inline constexpr double LongestRest = 320.0;

			double m_turn_seconds = 0.0;
			// Of the turns looked at together.
			int m_turns = 0;
			int m_late_turns = 0;
			bool m_late = false;
			int m_fields = 1;
			int m_looks_left_out = 0;
			double m_rest = ShortestRest;
			double m_since_change = 0.0;
		};

		int FewestFields() const { return IsSixty() ? 1 : 2; }

		std::atomic_bool m_sixty{false};
		std::atomic_bool m_ignores_host{false};
		Host m_host;
		Clock m_frame;
		// Of a turn that is now, the time since the one before.
		Clock m_since_turn;
		bool m_turn = true;
	};
} // namespace AVPE
