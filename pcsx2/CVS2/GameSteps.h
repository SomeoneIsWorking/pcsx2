// The places in the game's program where the port has work to do. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

namespace CVS2::GameSteps
{
	// Whether the game's instruction at `pc` is one of them.
	bool Has(u32 pc);
	// The game's thread, as it is about to run that instruction. It goes on at cpuRegs.pc, which a step may change.
	void Take(u32 pc);
} // namespace CVS2::GameSteps
