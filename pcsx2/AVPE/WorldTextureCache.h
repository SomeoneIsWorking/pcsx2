// Puts the finer textures of the 3D world in the place of the game's in the texture cache. Fork-local.

#pragma once

#include "GS/Renderers/HW/GSTextureCache.h"

#include <optional>
#include <string>
#include <utility>

// GS thread.
namespace AVPE::WorldTextureCache
{
	// Whether the draw at hand belongs to the 3D world: seen in perspective and tested against its depth. Everything flat,
	// letters and panels among it, is neither.
	bool IsWorldDraw();

	// The number of the use the draw at hand makes of a texture that may be made finer; TextureUse::None for all others.
	u32 UseOf(const GIFRegTEX0& TEX0, const GSTextureCache::SourceRegion& region, const GSVector2i* lod);
	// Its name, by what is in it and how it is used; nothing without a use.
	std::optional<std::string> NameOf(const GSTextureCache::HashCacheKey& key);
	// The finer texture an earlier play made.
	GSTexture* Find(const std::string& name, std::pair<u8, u8>* alpha);
	// Has it made; the game's own is shown until then.
	void Ask(const std::string& name, const GSTextureCache::HashCacheKey& key, const GIFRegTEX0& TEX0, const GIFRegTEXA& TEXA);
	// Once a frame.
	void PutIn();
} // namespace AVPE::WorldTextureCache
