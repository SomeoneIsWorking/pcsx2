// The game's letters at the window's resolution, traced from the pictures on the player's disc. Fork-local.

#pragma once

#include "common/Pcsx2Types.h"

#include <span>
#include <vector>

namespace AVPE
{
	// A letter is a small picture: light ink with soft edges and a dark shadow around it. The ink's outline is where its
	// coverage, seen as a smooth surface, passes a threshold; that line is drawn sharp at any size. What has no single
	// ink, as a coloured sign, is only enlarged smoothly.
	struct GlyphTrace
	{
		// Red in the lowest byte.
		struct Picture
		{
			int width = 0;
			int height = 0;
			std::vector<u32> data;
		};

		// The drawing reaches this many pixels over the letter's box on every side.
		static inline constexpr int Margin = 2;

		// `texels` are those of the letter's box, their alpha up to 128 as the console has it. The scales are window pixels
		// for a texel; the drawing is moved right by `phase`, a part of a pixel. The result is not multiplied by alpha.
		static Picture Draw(std::span<const u32> texels, int width, int height, float scale_x, float scale_y, float phase);

		static bool HasOneInk(std::span<const u32> texels);
	};
} // namespace AVPE
