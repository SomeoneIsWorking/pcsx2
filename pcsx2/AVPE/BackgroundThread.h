// Work that must never take time from the game. Fork-local.

#pragma once

namespace AVPE
{
	// The calling thread gets the lowest priority: the game goes first wherever there are too few cores.
	void StepBack();
} // namespace AVPE
