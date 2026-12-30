// A film's picture to its very edges when it is drawn larger. Fork-local.

#pragma once

#include "GS/GSRegs.h"
#include "GS/GSVector.h"

namespace AVPE::FilmEdges
{
	// The film is one sprite. Drawn larger, its last column lies between the picture's last texel and the empty one next to it, and
	// was mixed with black. `past` is where the sprite's texels end, half a texel past the last one.
	inline void StayInside(GIFRegCLAMP& clamp, const GSVector4& past)
	{
		clamp.WMS = CLAMP_REGION_CLAMP;
		clamp.WMT = CLAMP_REGION_CLAMP;
		clamp.MINU = 0;
		clamp.MINV = 0;
		clamp.MAXU = static_cast<u32>(past.x) - 1;
		clamp.MAXV = static_cast<u32>(past.y) - 1;
	}

	// Every second half frame is shown a line lower, and the line above it stayed black. The first line is held over it.
	// `source` and `shown` run from (x, y) to (z, w); `lower` is how far down the half frame was moved.
	inline void HoldFirstLine(GSVector4& source, GSVector4& shown, const float lower)
	{
		source.y -= lower * (source.w - source.y) / (shown.w - shown.y);
		shown.y -= lower;
	}
} // namespace AVPE::FilmEdges
