// The two searches the game spends nearly all of a save on, done by the PC. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"

#include "common/Pcsx2Defs.h"

#include <span>

namespace AVPE::NativeSaveSearch
{
	// In CBWJCompressor::CompressCore, where it begins to look for the longest earlier run of the next words.
	inline constexpr u32 RunPc = Symbol::CBWJCompressor_CompressCore_search;
	// The table that gives an object's identity for its address.
	inline constexpr u32 KeyPc = Symbol::GetKey__10CHashTableFPv;

	constexpr bool ShouldInstrumentEePc(const u32 pc)
	{
		return pc == RunPc || pc == KeyPc;
	}

	struct Run
	{
		// Words from the start of what was searched.
		u32 start = 0;
		s32 length = 0;

		bool operator==(const Run&) const = default;
	};

	// The first of the longest runs before `next` that `next` repeats, longer than `at_least_over`; a run ends at `next`
	// and has at most `longest` words.
	Run FindRun(std::span<const u16> words, u32 next, s32 longest, s32 at_least_over);

	// EE thread: takes the searches out of the game's code.
	void Install();
	// EE thread, at either pc: leaves the registers as the game's own search would.
	void Answer(u32 pc);
} // namespace AVPE::NativeSaveSearch
