// Which threads go before which. Fork-local.

#pragma once

namespace AVPE
{
	// The calling thread gets the lowest priority: the game goes first wherever there are too few cores.
	void StepBack();
	// The calling thread makes the game itself: a Mac runs it before other programs' work, as it does what draws a window.
	void StepForward();
} // namespace AVPE
