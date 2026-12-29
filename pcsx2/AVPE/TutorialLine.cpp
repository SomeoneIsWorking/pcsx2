// A tutorial's line stays for as long as its step does. Fork-local.

#include "AVPE/TutorialLine.h"

#include <bit>

namespace AVPE
{
	namespace
	{
		TutorialLine s_process_tutorial_line;
	} // namespace

	void TutorialLine::Forget(const u32 goal)
	{
		m_shown.erase(goal);
		if (m_newest == goal)
			m_newest = 0;
	}

	void TutorialLine::Keep(const Guest& guest, const u32 goal)
	{
		const NativeInputCallbacks::Access& read = guest.read;
		u32 active = 0;
		u32 text = 0;
		u32 manager = 0;
		u32 entries = 0;
		u32 count = 0;
		u32 now = 0;
		if (!read.word(goal + ActiveOffset, &active) || (active & 0xFF) == 0 || !read.word(goal + TextOffset, &text) || text == 0 ||
			!read.word(ManagerInstance, &manager) || !read.is_address(manager) || !read.word(manager + EntriesOffset, &entries) ||
			!read.word(manager + CountOffset, &count) || count == 0 || count > MaxEntries || !read.word(Symbol::tGameTime__10CGameTimer, &now))
		{
			Forget(goal);
			return;
		}
		for (u32 index = 0; index < count; index++)
		{
			const u32 slot = entries + index * sizeof(u32);
			u32 entry = 0;
			u32 shown = 0;
			u32 end = 0;
			if (!read.word(slot, &entry) || !read.is_address(entry) || !read.word(entry + EntryTextOffset, &shown) || shown != text)
				continue;
			if (m_shown.insert(goal).second)
				m_newest = goal;
			if (m_newest != goal || !read.word(entry + EntryEndOffset, &end))
				return;
			const float until = std::bit_cast<float>(now) + Rest;
			if (std::bit_cast<float>(end) >= until)
				return;
			guest.write(entry + EntryEndOffset, std::bit_cast<u32>(until));
			// Behind the others, which would wait for it.
			for (u32 next = index + 1; next < count; next++)
			{
				u32 other = 0;
				if (!read.word(entries + next * sizeof(u32), &other))
					return;
				guest.write(entries + (next - 1) * sizeof(u32), other);
				guest.write(entries + next * sizeof(u32), entry);
			}
			return;
		}
		Forget(goal);
	}

	TutorialLine& TutorialLine::Process()
	{
		return s_process_tutorial_line;
	}
} // namespace AVPE
