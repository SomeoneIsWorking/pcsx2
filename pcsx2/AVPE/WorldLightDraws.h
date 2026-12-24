// Tells WorldLight what the core is about to draw. Fork-local.

#pragma once

#include "GS/Renderers/HW/GSTextureCache.h"

#include <span>

// GS thread.
namespace AVPE::WorldLightDraws
{
	// The draw's settings are ready and may still be changed.
	void Before(GSTextureCache::Target* colour, GSTextureCache::Target* depth, const GSVertexTrace& trace, std::span<const GSVertex> corners, GSHWDrawConfig* config);
	void EndFrame();
} // namespace AVPE::WorldLightDraws
