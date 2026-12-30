// How much more than the original picture a wide window shows, and how a drawing says so on its way to the graphics chip. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

namespace CVS2
{
	// The game's picture has 640 columns. A wide one has `margin` more at each side; with a `shift` it shows a place that far to the right.
	// Both travel in the bits of the game's own SCISSOR register that the chip ignores, so each drawing carries its own.
	struct WideFrame
	{
		static constexpr int Columns = 640;
		static constexpr int MostMargin = 255;

		int margin = 0;
		int shift = 0;

		bool IsWide() const { return margin > 0; }

		// To be added to the register's value.
		u64 ToMark() const;
		static WideFrame FromMark(u64 scissor);

		// Any thread. The window's size in pixels: a frame of its shape, no narrower than the original.
		static void FitSurface(u32 width, u32 height);
		// The original 4:3 picture whatever the window is.
		static void TurnOn(bool on);
		// Columns to add at each side in this window.
		static int MarginOfWindow();
	};
} // namespace CVS2
