// How much more than the original picture a wide window shows, and how a drawing says so on its way to the graphics chip. Fork-local.

#include "CVS2/WideFrame.h"

#include <algorithm>
#include <atomic>

namespace CVS2
{
	namespace
	{
		// The unused bits: five above each of the register's four numbers.
		constexpr u32 PadBits = 5;
		constexpr u64 PadMask = (1 << PadBits) - 1;
		constexpr u32 LowMarginAt = 11;
		constexpr u32 HighMarginAt = 27;
		constexpr u32 LowShiftAt = 43;
		constexpr u32 HighShiftAt = 59;
		constexpr int ShiftZero = 1 << (2 * PadBits - 1);

		std::atomic_int s_margin{0};
		std::atomic_bool s_on{true};
	} // namespace

	u64 WideFrame::ToMark() const
	{
		if (!IsWide())
			return 0;
		const u64 columns = static_cast<u64>(margin);
		const u64 moved = static_cast<u64>(std::clamp(shift + ShiftZero, 0, 2 * ShiftZero - 1));
		return (columns & PadMask) << LowMarginAt | (columns >> PadBits & PadMask) << HighMarginAt | (moved & PadMask) << LowShiftAt |
		       (moved >> PadBits & PadMask) << HighShiftAt;
	}

	WideFrame WideFrame::FromMark(const u64 scissor)
	{
		const auto part = [scissor](const u32 low, const u32 high) {
			return static_cast<int>((scissor >> low & PadMask) | (scissor >> high & PadMask) << PadBits);
		};
		WideFrame frame;
		frame.margin = part(LowMarginAt, HighMarginAt);
		if (frame.IsWide())
			frame.shift = part(LowShiftAt, HighShiftAt) - ShiftZero;
		return frame;
	}

	void WideFrame::FitSurface(const u32 width, const u32 height)
	{
		if (width == 0 || height == 0)
			return;
		// 640 columns are four thirds of the height.
		const int columns = static_cast<int>(static_cast<u64>(width) * 3 * Columns / (static_cast<u64>(height) * 4));
		s_margin.store(std::clamp((columns - Columns + 1) / 2, 0, MostMargin), std::memory_order_relaxed);
	}

	void WideFrame::TurnOn(const bool on)
	{
		s_on.store(on, std::memory_order_relaxed);
	}

	int WideFrame::MarginOfWindow()
	{
		return s_on.load(std::memory_order_relaxed) ? s_margin.load(std::memory_order_relaxed) : 0;
	}
} // namespace CVS2
