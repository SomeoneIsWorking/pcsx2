// How a draw uses one of the game's textures, as far as a finer one depends on it. Fork-local.

#pragma once

#include "AVPE/LeafEdges.h"
#include "GS/GSRegs.h"

namespace AVPE
{
	// The game draws the same texture in more than one way: whole as ground, whatever its alpha, and as a patch over other ground.
	struct TextureUse
	{
		// The right side goes on at the left, and the bottom at the top.
		bool repeats_across = true;
		bool repeats_down = true;
		// Leaves: what is clear is never seen.
		bool cut_out = false;

		static TextureUse Of(const GIFRegCLAMP& clamp, const GIFRegTEST& test)
		{
			return {.repeats_across = clamp.WMS == CLAMP_REPEAT, .repeats_down = clamp.WMT == CLAMP_REPEAT, .cut_out = LeafEdges::IsCutOut(test)};
		}

		// Each use has a texture of its own, so the number is part of its name. 0 stands for no finer texture.
		static inline constexpr u32 None = 0;
		u32 Number() const { return 1u + (repeats_across ? 1u : 0u) + (repeats_down ? 2u : 0u) + (cut_out ? 4u : 0u); }
	};
} // namespace AVPE
