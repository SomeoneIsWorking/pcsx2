// The two searches the game spends nearly all of a save on, done by the PC. Fork-local.

#include "AVPE/NativeSaveSearch.h"

#include "AVPE/GuestObjects.h"
#include "R5900.h"
#include "vtlb.h"

#include <algorithm>
#include <array>
#include <vector>

namespace AVPE::NativeSaveSearch
{
	namespace
	{
		// b <search done>; nop
		constexpr std::array<u32, 2> SkipSearch{
			0x10000000 | ((Symbol::CBWJCompressor_CompressCore_search_done - RunPc - 4) / 4), 0};
		// jr $ra; nop
		constexpr std::array<u32, 2> ReturnAtOnce{0x03E00008, 0};

		// CBWJCompressor
		constexpr u32 BufferOffset = 0x00;
		constexpr u32 NextOffset = 0x04;
		constexpr u32 WindowOffset = 0x20;
		constexpr u32 LongestOffset = 0x24;
		constexpr u32 MostWords = 0x10000;

		// A row of the table, and an entry of a row.
		struct Row
		{
			u32 entries;
			s32 last;
			u32 unknown;
		};
		struct Entry
		{
			u32 key;
			u32 value;
			u32 unknown;
		};
		constexpr s32 MostRows = 0x10000;
		constexpr s32 MostEntries = 0x100000;

		void AnswerRun()
		{
			auto& registers = cpuRegs.GPR.n;
			const u32 compressor = registers.s3.UL[0];
			u32 buffer = 0;
			u32 next = 0;
			u32 window = 0;
			u32 longest = 0;
			if (!GuestObjects::ReadWord(compressor + BufferOffset, &buffer) || !GuestObjects::ReadWord(compressor + NextOffset, &next) ||
				!GuestObjects::ReadWord(compressor + WindowOffset, &window) || !GuestObjects::ReadWord(compressor + LongestOffset, &longest))
			{
				return;
			}
			registers.a1.UD[0] = next;
			const u32 before = std::min({window, (next - buffer) / 2, MostWords});
			static std::vector<u16> s_words;
			s_words.resize(before + std::min(longest, MostWords));
			const u32 start = next - before * 2;
			if (!GuestObjects::ReadBytes(start, s_words.data(), static_cast<u32>(s_words.size() * 2)))
				return;
			const Run run = FindRun(s_words, before, static_cast<s32>(longest), registers.s1.SL[0]);
			if (run.length == 0)
				return;
			registers.s0.UD[0] = start + run.start * 2;
			registers.s1.UD[0] = static_cast<u32>(run.length);
		}

		u32 FindKey(const u32 table, const u32 key)
		{
			struct
			{
				s32 last;
				u32 rows;
			} head{};
			static std::vector<Row> s_rows;
			static std::vector<Entry> s_entries;
			if (!GuestObjects::ReadBytes(table, &head, sizeof(head)) || head.last < 0 || head.last >= MostRows)
				return 0;
			s_rows.resize(static_cast<size_t>(head.last) + 1);
			if (!GuestObjects::ReadBytes(head.rows, s_rows.data(), static_cast<u32>(s_rows.size() * sizeof(Row))))
				return 0;
			for (const Row& row : s_rows)
			{
				if (row.last < 0 || row.last >= MostEntries)
					continue;
				s_entries.resize(static_cast<size_t>(row.last) + 1);
				if (!GuestObjects::ReadBytes(row.entries, s_entries.data(), static_cast<u32>(s_entries.size() * sizeof(Entry))))
					continue;
				const auto found = std::ranges::find(s_entries, key, &Entry::key);
				// The game goes on to the next row after an entry that holds nothing.
				if (found != s_entries.end() && found->value != 0)
					return found->value;
			}
			return 0;
		}
	} // namespace

	Run FindRun(const std::span<const u16> words, const u32 next, const s32 longest, const s32 at_least_over)
	{
		Run best{.length = 0};
		s32 over = std::max(at_least_over, 0);
		const u16* const following = words.data() + next;
		// A run that is long enough has the next words' first at its start and their last needed one after it. Few places have
		// both, so a block at a time is asked for any, which the compiler makes one comparison of many words.
		constexpr u32 Block = 64;
		for (u32 start = 0; over < longest && start + static_cast<u32>(over) < next;)
		{
			const u16* const first = words.data() + start;
			const u16* const last = first + over;
			if (start + static_cast<u32>(over) + Block <= next)
			{
				u16 any = 0;
				for (u32 index = 0; index < Block; index++)
					any |= static_cast<u16>((first[index] == following[0]) & (last[index] == following[over]));
				if (any == 0)
				{
					start += Block;
					continue;
				}
			}
			const u32 end = std::min(start + Block, next);
			for (; start < end; start++)
			{
				if (words[start] != following[0])
					continue;
				s32 length = 1;
				while (length < longest && start + length < next && words[start + length] == following[length])
					length++;
				if (length <= over)
					continue;
				best = {.start = start, .length = length};
				over = length;
			}
		}
		return best;
	}

	void Install()
	{
		vtlb_memSafeWriteBytes(RunPc, SkipSearch.data(), sizeof(SkipSearch));
		vtlb_memSafeWriteBytes(KeyPc, ReturnAtOnce.data(), sizeof(ReturnAtOnce));
	}

	void Answer(const u32 pc)
	{
		if (pc == RunPc)
			AnswerRun();
		else
			cpuRegs.GPR.n.v0.SD[0] = static_cast<s32>(FindKey(cpuRegs.GPR.n.a0.UL[0], cpuRegs.GPR.n.a1.UL[0]));
	}
} // namespace AVPE::NativeSaveSearch
