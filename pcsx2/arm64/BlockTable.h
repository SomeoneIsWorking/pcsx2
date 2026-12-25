// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

#pragma once

#include "common/Pcsx2Defs.h"

#include <algorithm>
#include <map>
#include <unordered_map>
#include <vector>

// The translated blocks of one processor by the address of their first instruction, and the jumps that lead from one
// straight into another. Does for arm64 what x86's BaseBlocks does. Addresses are physical.
class BlockTable
{
public:
	// The guest's code as it was translated.
	using Words = std::vector<u32>;

	// No block is longer: a page, and an instruction that belongs to its last.
	static constexpr u32 MaxWords = 0x1000 / 4 + 1;

	// `untranslated` is where a jump to a block that does not exist goes.
	void Reset(const void* untranslated);

	// Comes before the jumps that lead to it.
	void Add(u32 start, const void* code);
	// Comes when the block is complete. Until then it covers nothing.
	void Keep(u32 start, const u32* words, u32 count);

	// Every jump that led to it goes to `untranslated` again. Its own code stays, for it may be running.
	void Remove(u32 start);

	// Writes a jump to `target` into the open code. It follows the target when that is translated or removed.
	void EmitJump(u32 target);

	// Calls `action(start, words)` for every block with a word in [begin, end). The action may remove it.
	template <typename Action>
	void ForOverlapping(const u32 begin, const u32 end, const Action& action)
	{
		if (!IsMarked(begin, end))
			return;

		const u32 first = begin & ~(LineSize - 1);
		const u32 last = (end + LineSize - 1) & ~(LineSize - 1);
		constexpr u32 reach = MaxWords * 4;
		bool used = false;
		auto entry = m_blocks.lower_bound(first > reach ? first - reach : 0);
		while (entry != m_blocks.end() && entry->first < last)
		{
			const auto current = entry++;
			const u32 stop = current->first + static_cast<u32>(current->second.words.size()) * 4;
			used |= stop > first;
			if (current->first < end && stop > begin)
				action(current->first, current->second.words);
		}
		if (!used)
			Unmark(first, last);
	}

private:
	struct Entry
	{
		Words words;
		const void* code;
	};

	// The second processor asks for every word that it writes. Most lie in lines without a block.
	static constexpr u32 LineSize = 64;
	static constexpr u32 AddressSpace = 0x20000000;

	bool IsMarked(u32 begin, u32 end) const;
	void Unmark(u32 begin, u32 end);
	static void Point(u32* jump, const void* target);

	const void* m_untranslated = nullptr;
	std::map<u32, Entry> m_blocks;
	std::unordered_multimap<u32, u32*> m_jumps;
	std::vector<bool> m_marks = std::vector<bool>(AddressSpace / LineSize); // lines that may have a block
};
