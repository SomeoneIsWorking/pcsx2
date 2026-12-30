// Shots on their way out of a wide picture. Fork-local.

#include "CVS2/PassingShots.h"

#include "Memory.h"
#include "vtlb.h"

#include "slus_202_46_symbols.hpp"

#include <algorithm>
#include <cstdlib>

namespace CVS2
{
	namespace
	{
		namespace Game = Symbols::slus_202_46;

		// In a work: its place, whole numbers, and which layer it is drawn in; in a free one the next free one.
		constexpr u32 PlaceX = 0x3e;
		constexpr u32 PlaceY = 0x42;
		constexpr u32 Layer = 0x24;
		constexpr u32 NextFree = 0x08;

		// What is drawn: for each layer a count and that many works.
		constexpr u32 Layers = 8;
		constexpr u32 LayerSize = 0x80;
		constexpr u32 CameraX = 0x06;
		constexpr float ColumnsPerPlace = 1.625f;
		// Farther than any shot reaches from its own place.
		constexpr float ShotSize = 100.0f;
	} // namespace

	std::vector<PassingShots::Drawn>::const_iterator PassingShots::Find(const std::vector<Drawn>& drawn, const u32 work)
	{
		return std::find_if(drawn.begin(), drawn.end(), [work](const Drawn& one) { return one.work == work; });
	}

	void PassingShots::Leave(const u32 work)
	{
		Leaver leaver{.work = work};
		if (vtlb_memSafeReadBytes(work, leaver.kept.data(), sizeof(Work)))
			m_leavers.push_back(leaver);
	}

	void PassingShots::LetFly(const std::vector<Drawn>& now)
	{
		const int camera = static_cast<s16>(memRead16(Game::scroll_work + CameraX));
		for (const Leaver& leaver : m_leavers)
		{
			const auto before = Find(m_drawn, leaver.work);
			if (before == m_drawn.end() || Find(now, leaver.work) != now.end())
				continue;
			const Shot shot{
				.kept = leaver.kept, .x = before->x + before->step_x, .y = before->y + before->step_y, .step_x = before->step_x, .step_y = before->step_y};
			// Outwards.
			if ((shot.x - camera) * shot.step_x > 0)
				m_shots.push_back(shot);
		}
		m_leavers.clear();
	}

	void PassingShots::Join(const float reach)
	{
		std::vector<Drawn> now;
		for (u32 layer = 0; layer < Layers; layer++)
		{
			const u32 count = std::min<u32>(memRead8(Game::Trans_stk_ctr + layer), LayerSize);
			for (u32 i = 0; i < count; i++)
			{
				const u32 work = memRead32(Game::Trans_stk_ptr + (layer * LayerSize + i) * 4);
				Drawn drawn{.work = work, .x = static_cast<s16>(memRead16(work + PlaceX)), .y = static_cast<s16>(memRead16(work + PlaceY))};
				if (const auto before = Find(m_drawn, work); before != m_drawn.end())
				{
					drawn.step_x = drawn.x - before->x;
					drawn.step_y = drawn.y - before->y;
				}
				now.push_back(drawn);
			}
		}
		for (Shot& shot : m_shots)
		{
			shot.x += shot.step_x;
			shot.y += shot.step_y;
		}
		LetFly(now);
		m_drawn = std::move(now);

		const int camera = static_cast<s16>(memRead16(Game::scroll_work + CameraX));
		std::erase_if(m_shots, [&](const Shot& shot) { return static_cast<float>(std::abs(shot.x - camera)) * ColumnsPerPlace > reach + ShotSize; });

		u32 work = memRead32(Game::Work_free_top);
		u32 free = memRead16(Game::Work_free_ctr);
		for (const Shot& shot : m_shots)
		{
			const u32 layer = shot.kept[Layer];
			const u32 count = layer < Layers ? memRead8(Game::Trans_stk_ctr + layer) : LayerSize;
			if (free == 0 || count >= LayerSize - 1)
				break;
			Borrowed borrowed{.work = work, .count_at = Game::Trans_stk_ctr + layer, .count = static_cast<u8>(count)};
			vtlb_memSafeReadBytes(work, borrowed.kept.data(), sizeof(Work));
			const u32 next = memRead32(work + NextFree);
			vtlb_memSafeWriteBytes(work, shot.kept.data(), sizeof(Work));
			memWrite16(work + PlaceX, static_cast<u16>(shot.x));
			memWrite16(work + PlaceY, static_cast<u16>(shot.y));
			memWrite32(Game::Trans_stk_ptr + (layer * LayerSize + count) * 4, work);
			memWrite8(borrowed.count_at, static_cast<u8>(count + 1));
			m_borrowed.push_back(borrowed);
			work = next;
			free--;
		}
	}

	void PassingShots::Part()
	{
		for (; !m_borrowed.empty(); m_borrowed.pop_back())
		{
			const Borrowed& borrowed = m_borrowed.back();
			vtlb_memSafeWriteBytes(borrowed.work, borrowed.kept.data(), sizeof(Work));
			memWrite8(borrowed.count_at, borrowed.count);
		}
	}

	void PassingShots::Forget()
	{
		m_drawn.clear();
		m_leavers.clear();
		m_shots.clear();
	}
} // namespace CVS2
