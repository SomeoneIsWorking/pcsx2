// A tutorial's line stays for as long as its step does. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeProfileName.h"

#include <unordered_set>

namespace AVPE
{
	// The game takes a line away after some seconds and prints it again later, so that a player who looks up in between
	// does not know what to do. The newest line is kept until its step is done or another step prints one.
	class TutorialLine final
	{
	public:
		using Guest = NativeProfileName::Guest;

		// The goal of a step in a0, once a tick.
		static inline constexpr u32 GoalPc = Symbol::Process__19GTutorialGoalActionFv;
		// A byte; and what the goal gives to Print.
		static inline constexpr u32 ActiveOffset = 0x15C;
		static inline constexpr u32 TextOffset = 0x274;
		// GScrollingTextManager's array of entries. It takes away the first alone, once its time is over.
		static inline constexpr u32 ManagerInstance = Symbol::pThe__21GScrollingTextManager;
		static inline constexpr u32 EntriesOffset = 0x34;
		static inline constexpr u32 CountOffset = 0x38;
		static inline constexpr u32 MaxEntries = 32;
		static inline constexpr u32 EntryEndOffset = 0x78;
		static inline constexpr u32 EntryTextOffset = 0x7C;
		// In the game's seconds; what is left of the line after its step.
		static inline constexpr float Rest = 0.5f;

		// EE thread, at GoalPc.
		void Keep(const Guest& guest, u32 goal);

		static TutorialLine& Process();

	private:
		void Forget(u32 goal);

		// The goals whose lines are shown, and the one that printed last.
		std::unordered_set<u32> m_shown;
		u32 m_newest = 0;
	};
} // namespace AVPE
