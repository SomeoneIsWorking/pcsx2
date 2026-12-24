// The searches the game spends nearly all of a save on, done by the PC. Fork-local.

#include "AVPE/NativeSaveSearch.h"

#include "R5900.h"
#include "vtlb.h"

#include <algorithm>
#include <array>

namespace AVPE::NativeSaveSearch
{
	namespace
	{
		// b <search done>; nop
		constexpr std::array<u32, 2> SkipSearch{
			0x10000000 | ((Symbol::CBWJCompressor_CompressCore_search_done - RunPc - 4) / 4), 0};
		// jr $ra; nop
		constexpr std::array<u32, 2> ReturnAtOnce{0x03E00008, 0};
		// b <first object found>, over the call of Search and of the first SearchNext.
		constexpr u32 SkipObjects = 0x10000000 | ((Symbol::GObject_SavePointer_search_done - ObjectPc - 4) / 4);
		// Save writes the name of each field it is at into a text that nothing reads.
		constexpr u32 Nothing = 0;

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

		// Words of an object that say where it hangs in the game's tree of objects.
		constexpr u32 FirstChildOffset = 0x08;
		constexpr u32 ParentOffset = 0x0C;
		constexpr u32 NextChildOffset = 0x10;
		constexpr u32 MostObjects = 0x10000;

		// What the game holds there, where it is: a save asks some thousand times.
		template <typename T>
		std::span<const T> At(const std::span<const u8> memory, const u32 address, const u32 count)
		{
			const u64 end = static_cast<u64>(address) + static_cast<u64>(count) * sizeof(T);
			if (address % alignof(T) != 0 || end > memory.size())
				return {};
			return {reinterpret_cast<const T*>(memory.data() + address), count};
		}

		u32 WordAt(const std::span<const u8> memory, const u32 address)
		{
			const std::span<const u32> word = At<u32>(memory, address, 1);
			return word.empty() ? 0 : word.front();
		}

		std::span<const u8> GameMemory()
		{
			return {eeMem->Main, Ps2MemSize::MainRam};
		}

		void AnswerRun()
		{
			auto& registers = cpuRegs.GPR.n;
			const std::span<const u8> memory = GameMemory();
			const u32 compressor = registers.s3.UL[0];
			const u32 buffer = WordAt(memory, compressor + BufferOffset);
			const u32 next = WordAt(memory, compressor + NextOffset);
			const u32 window = WordAt(memory, compressor + WindowOffset);
			const u32 longest = std::min(WordAt(memory, compressor + LongestOffset), MostWords);
			registers.a1.UD[0] = next;
			const u32 before = std::min({window, (next - buffer) / 2, MostWords});
			const u32 start = next - before * 2;
			const std::span<const u16> words = At<u16>(memory, start, before + longest);
			if (words.empty())
				return;
			const Run run = FindRun(words, before, static_cast<s32>(longest), registers.s1.SL[0]);
			if (run.length == 0)
				return;
			registers.s0.UD[0] = start + run.start * 2;
			registers.s1.UD[0] = static_cast<u32>(run.length);
		}

		u32 FindKey(const std::span<const u8> memory, const u32 table, const u32 key)
		{
			const s32 last = static_cast<s32>(WordAt(memory, table));
			if (last < 0 || last >= MostRows)
				return 0;
			for (const Row& row : At<Row>(memory, WordAt(memory, table + 4), static_cast<u32>(last) + 1))
			{
				if (row.last < 0 || row.last >= MostEntries)
					continue;
				const std::span<const Entry> entries = At<Entry>(memory, row.entries, static_cast<u32>(row.last) + 1);
				const auto found = std::ranges::find(entries, key, &Entry::key);
				// The game goes on to the next row after an entry that holds nothing.
				if (found != entries.end() && found->value != 0)
					return found->value;
			}
			return 0;
		}
	} // namespace

	bool IsInTree(const std::span<const u8> memory, u32 object, const u32 root)
	{
		// What a freed object still says of its parent is not enough: the parent must have it among its children.
		for (u32 seen = 0; seen < MostObjects;)
		{
			const u32 parent = WordAt(memory, object + ParentOffset);
			if (parent == 0)
				return false;
			u32 child = WordAt(memory, parent + FirstChildOffset);
			for (; child != 0 && child != object && seen < MostObjects; seen++)
				child = WordAt(memory, child + NextChildOffset);
			if (child != object)
				return false;
			if (parent == root)
				return true;
			object = parent;
			seen++;
		}
		return false;
	}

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
		vtlb_memSafeWriteBytes(ObjectPc, &SkipObjects, sizeof(SkipObjects));
		vtlb_memSafeWriteBytes(Symbol::GObject_Save_field_text, &Nothing, sizeof(Nothing));
	}

	void Answer(const u32 pc)
	{
		auto& registers = cpuRegs.GPR.n;
		if (pc == RunPc)
			AnswerRun();
		else if (pc == KeyPc)
			registers.v0.SD[0] = static_cast<s32>(FindKey(GameMemory(), registers.a0.UL[0], registers.a1.UL[0]));
		else
			registers.v0.UD[0] = IsInTree(GameMemory(), registers.s1.UL[0], Symbol::TheFirstObject) ? registers.s1.UL[0] : 0;
	}
} // namespace AVPE::NativeSaveSearch
