// Leaves without a light rim. Fork-local.

#pragma once

#include "GS/GSRegs.h"

namespace AVPE::LeafEdges
{
	// The game tests a leaf's opacity against half. More stands in the way of all that is drawn behind it later.
	inline constexpr u32 Half = 64;
	// Nine tenths of a leaf's 124.
	inline constexpr int NearlySolid = 112;

	inline bool IsCutOut(const GIFRegTEST& test)
	{
		return test.ATE != 0 && test.ATST == ATST_GREATER && test.AFAIL == AFAIL_FB_ONLY && test.AREF == Half;
	}

	// Whether a draw is leaves, whose edges the shader narrows to one pixel. As the game has them they go from clear to solid over a
	// whole texel. What is half there or a little more is mixed with the sky and then keeps the leaves behind it away: a rim of
	// less than a pixel on the PS2, a white outline where the picture is drawn larger.
	inline bool AreIn(const GIFRegTEST& test, const GIFRegALPHA& blend, const int most_opaque)
	{
		const bool blends = blend.A == 0 && blend.B == 1 && blend.C == 0 && blend.D == 1;
		// What fades as a whole has no solid part to keep.
		return blends && IsCutOut(test) && most_opaque > NearlySolid;
	}
} // namespace AVPE::LeafEdges
