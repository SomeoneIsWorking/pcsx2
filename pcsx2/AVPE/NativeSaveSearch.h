// The searches the game spends nearly all of a save on, done by the PC. Fork-local.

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
	// In GObject::SavePointer, where it begins to go through every object of the mission for the one pointed at.
	inline constexpr u32 ObjectPc = Symbol::GObject_SavePointer_search;

	constexpr bool ShouldInstrumentEePc(const u32 pc)
	{
		return pc == RunPc || pc == KeyPc || pc == ObjectPc;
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

	// Whether an address is that of an object in the tree under `root`, and not of one that is gone.
	bool IsInTree(std::span<const u8> memory, u32 object, u32 root);

	// EE thread: takes the searches out of the game's code.
	void Install();
	// EE thread, at any of the pcs: leaves the registers as the game's own search would.
	void Answer(u32 pc);
} // namespace AVPE::NativeSaveSearch
