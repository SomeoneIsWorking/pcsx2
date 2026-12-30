// The options without their MEMORY CARD entry. Fork-local.

#include "CVS2/OptionMenu.h"

#include "CVS2/StepAt.h"

#include "R5900.h"

#include "slus_202_46_symbols.hpp"

#include <bit>

namespace CVS2
{
	namespace
	{
		namespace Game = Symbols::slus_202_46;

		// Inside OptionModeMain, the cursor has moved and nothing is placed by it yet.
		constexpr u32 CursorHasMoved = Game::OptionModeMain + 0x2c;
		// Inside op_model_007, the two places that make a height of the cursor, in v1 and in a0.
		constexpr u32 BarStarts = Game::op_model_007 + 0x64;
		constexpr u32 BarMoves = Game::op_model_007 + 0x10c;

		constexpr std::array<StepAt, 5> Steps{{
			{Game::op_menu_set00, 0x27bdffc0},
			{CursorHasMoved, 0x0c0b6040},
			{Game::op_model_006, 0x27bdffe0},
			{BarStarts, 0x00031140},
			{BarMoves, 0x00041940},
		}};

		// The entries: 0 to 3, this one, HISTORY, the ending's own once it is won, EXIT.
		constexpr u32 MemoryCard = 4;
		constexpr float RowHeight = 122.0f;

		// In the work Sys points at.
		constexpr u32 OptionState = 0x03;
		constexpr u32 Cursor = 0x05;
		constexpr u32 InMenu = 1;

		// In a label's work.
		constexpr u32 LabelState = 0x04;
		constexpr u32 LabelEntry = 0x22;
		constexpr u32 LabelHeight = 0x34;

		// The heights beside the entries behind it, each one row up.
		constexpr std::array<float, 3> DiamondHeights{-68.0f, -180.0f, -296.0f};

		u32 Row(const u32 entry)
		{
			return entry > MemoryCard ? entry - 1 : entry;
		}

		OptionMenu s_process_option_menu;
	} // namespace

	bool OptionMenu::IsStep(const u32 pc)
	{
		return IsOneOf(Steps, pc);
	}

	OptionMenu& OptionMenu::Process()
	{
		return s_process_option_menu;
	}

	void OptionMenu::Step(const u32 pc)
	{
		switch (pc)
		{
			case Game::op_menu_set00:
				PlaceDiamond();
				break;
			case CursorHasMoved:
				PassEntry();
				break;
			case Game::op_model_006:
				PlaceLabel(cpuRegs.GPR.n.a0.UL[0]);
				break;
			case BarStarts:
				cpuRegs.GPR.n.v1.UD[0] = Row(cpuRegs.GPR.n.v1.UL[0]);
				break;
			case BarMoves:
				cpuRegs.GPR.n.a0.UD[0] = Row(cpuRegs.GPR.n.a0.UL[0]);
				break;
			default:
				break;
		}
	}

	void OptionMenu::PlaceDiamond() const
	{
		for (u32 i = 0; i < DiamondHeights.size(); ++i)
			memWrite32(Game::op_model_008_pos + (MemoryCard + 1 + i) * 8 + 4, std::bit_cast<u32>(DiamondHeights[i]));
	}

	void OptionMenu::PassEntry()
	{
		const u32 sys = memRead32(Game::Sys);
		if (memRead8(sys + OptionState) != InMenu)
			return;
		if (memRead8(sys + Cursor) == MemoryCard)
			memWrite8(sys + Cursor, m_cursor > MemoryCard ? MemoryCard - 1 : MemoryCard + 1);
		m_cursor = memRead8(sys + Cursor);
	}

	void OptionMenu::PlaceLabel(const u32 work) const
	{
		const u32 entry = memRead8(work + LabelEntry);
		if (entry == MemoryCard)
			// It is shown by its first move.
			cpuRegs.pc = cpuRegs.GPR.n.ra.UL[0];
		else if (entry > MemoryCard && memRead8(work + LabelState) == 0)
			memWrite32(work + LabelHeight, std::bit_cast<u32>(std::bit_cast<float>(memRead32(work + LabelHeight)) + RowHeight));
	}
} // namespace CVS2
