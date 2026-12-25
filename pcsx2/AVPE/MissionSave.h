// What a save holds of a mission, written by the PC from a copy of the game's memory. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"

#include "common/Pcsx2Defs.h"

#include <span>
#include <vector>

namespace AVPE::MissionSave
{
	// Where the game would go through all of the mission's objects and fields while its picture stands still.
	inline constexpr u32 SavePc = Symbol::SaveAll__7GObjectFR15CLoadSaveBuffer;
	// The record before a slot's packed stream, and the size a slot is filled up to.
	inline constexpr size_t RecordSize = 0x118;
	inline constexpr size_t SlotSize = 0x7E400;

	struct Word
	{
		u32 address = 0;
		u32 value = 0;

		bool operator==(const Word&) const = default;
	};
	// The identities that objects without one are given, in the game's order, and its count of them. The game gives them
	// while it writes, and loses what points at an object it has not come to yet.
	std::vector<Word> MissingIdentities(std::span<const u8> memory);
	// What GObject::SaveAll writes, byte for byte. Changes marks of the objects in the copy.
	std::vector<u8> Write(std::span<u8> memory);
	// A slot's file: the game's record, then `begun` and the mission, packed.
	std::vector<u8> SlotOf(std::span<const u8> record, std::vector<u8> begun, std::span<u8> memory);
} // namespace AVPE::MissionSave
