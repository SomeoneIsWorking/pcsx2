// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

#include "arm64/BlockTable.h"
#include "arm64/AsmHelpers.h"

#include "common/Assertions.h"
#include "common/HostSys.h"

void BlockTable::Reset(const void* untranslated)
{
	m_untranslated = untranslated;
	m_jumps.clear();
	m_blocks.clear();
	std::fill(m_marks.begin(), m_marks.end(), false);
}

void BlockTable::Add(const u32 start, const void* code)
{
	m_blocks[start] = {{}, code};
	const auto [first, last] = m_jumps.equal_range(start);
	for (auto jump = first; jump != last; ++jump)
		Point(jump->second, code);
}

void BlockTable::Keep(const u32 start, const u32* words, const u32 count)
{
	pxAssertRel(count <= MaxWords, "a block too long");
	m_blocks[start].words.assign(words, words + count);
	for (u32 line = start / LineSize; line * LineSize < std::min(start + count * 4, AddressSpace); line++)
		m_marks[line] = true;
}

void BlockTable::Remove(const u32 start)
{
	if (m_blocks.erase(start) == 0)
		return;
	const auto [first, last] = m_jumps.equal_range(start);
	for (auto jump = first; jump != last; ++jump)
		Point(jump->second, m_untranslated);
}

void BlockTable::EmitJump(const u32 target)
{
	const auto entry = m_blocks.find(target);
	const void* const code = entry == m_blocks.end() ? m_untranslated : entry->second.code;
	vixl::aarch64::SingleEmissionCheckScope guard(armAsm);
	u8* const jump = armGetCurrentCodePointer();
	const s64 distance = GetPCDisplacement(jump, code);
	pxAssertRel(vixl::IsInt26(distance), "a block out of reach");
	armAsm->b(distance);
	m_jumps.emplace(target, reinterpret_cast<u32*>(jump));
}

bool BlockTable::IsMarked(const u32 begin, const u32 end) const
{
	for (u32 line = begin / LineSize; line * LineSize < std::min(end, AddressSpace); line++)
	{
		if (m_marks[line])
			return true;
	}
	return false;
}

void BlockTable::Unmark(const u32 begin, const u32 end)
{
	for (u32 line = begin / LineSize; line * LineSize < std::min(end, AddressSpace); line++)
		m_marks[line] = false;
}

void BlockTable::Point(u32* const jump, const void* const target)
{
	constexpr u32 b = 0x14000000;
	HostSys::BeginCodeWrite();
	*jump = b | (static_cast<u32>(GetPCDisplacement(jump, target)) & 0x03FFFFFF);
	HostSys::EndCodeWrite();
	HostSys::FlushInstructionCache(jump, sizeof(u32));
}
