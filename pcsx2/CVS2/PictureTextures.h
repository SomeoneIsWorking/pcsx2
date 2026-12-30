// Puts the fighters' finer pictures in the place of the tiles that name them. Fork-local.

#pragma once

#include "GS/Renderers/HW/GSTextureCache.h"

#include <optional>
#include <utility>

namespace CVS2::PictureTextures
{
	// GS thread, all of it. Whether the game draws a tile that may be one of PictureSwap's.
	bool MayBeTag(const GIFRegTEX0& TEX0, const GSTextureCache::SourceRegion& region);
	// The picture the tile names, in the colours given, or null when it is one of the game's own tiles.
	GSTexture* Make(const GIFRegTEX0& TEX0, const GIFRegTEXA& TEXA, const GSTextureCache::SourceRegion& region, const u32* clut, std::pair<u8, u8>* alpha);
} // namespace CVS2::PictureTextures
