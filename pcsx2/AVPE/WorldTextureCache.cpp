// Puts the finer textures of the 3D world in the place of the game's in the texture cache. Fork-local.

#include "AVPE/WorldTextureCache.h"

#include "AVPE/WorldTextures.h"
#include "GS/Renderers/Common/GSDevice.h"
#include "GS/Renderers/Common/GSRenderer.h"

#include "common/AlignedMalloc.h"

#include <cstring>
#include <map>
#include <memory>

namespace AVPE::WorldTextureCache
{
	namespace
	{
		// Textures put on the graphics card in one frame, so that many at once do not hold it up.
		constexpr u32 MostInAFrame = 4;

		std::map<std::string, GSTextureCache::HashCacheKey> s_keys;
		std::vector<WorldTextures::Finished> s_waiting;

		GSTexture* Create(const TextureMaker::Made& made)
		{
			GSTexture* const texture = g_gs_device->CreateTexture(static_cast<int>(made.width), static_cast<int>(made.height), TextureMaker::Levels, GSTexture::Format::BC7);
			if (!texture)
				return nullptr;
			const u8* blocks = made.blocks.data();
			for (u32 level = 0; level < TextureMaker::Levels; level++)
			{
				const u32 width = made.width >> level;
				const u32 height = made.height >> level;
				texture->Update(GSVector4i(0, 0, static_cast<int>(width), static_cast<int>(height)), blocks, static_cast<int>(BlockCompression::RowBytes(width)), static_cast<int>(level));
				blocks += BlockCompression::PictureBytes(width, height);
			}
			texture->ClearMipmapGenerationFlag();
			return texture;
		}
	} // namespace

	bool IsWorldDraw()
	{
		const GSDrawingContext& context = *g_gs_renderer->m_context;
		return g_gs_renderer->PRIM->TME != 0 && g_gs_renderer->PRIM->FST == 0 && context.TEST.ZTE != 0 && context.TEST.ZTST >= ZTST_GEQUAL;
	}

	u32 UseOf(const GIFRegTEX0& TEX0, const GSTextureCache::SourceRegion& region, const GSVector2i* const lod)
	{
		if (!WorldTextures::Process().IsOn() || !g_gs_device->Features().bptc_textures || !IsWorldDraw())
			return TextureUse::None;
		if (region.HasX() || region.HasY() || (lod && lod->x != lod->y) || !TextureMaker::IsWorthIt(1u << TEX0.TW, 1u << TEX0.TH))
			return TextureUse::None;
		const GSDrawingContext& context = *g_gs_renderer->m_context;
		return TextureUse::Of(context.CLAMP, context.TEST).Number();
	}

	std::optional<std::string> NameOf(const GSTextureCache::HashCacheKey& key)
	{
		if (key.world_use == TextureUse::None)
			return std::nullopt;
		return fmt::format("{:016x}-{:016x}-{}x{}-{}", key.TEX0Hash, key.CLUTHash, 1u << key.TEX0.TW, 1u << key.TEX0.TH, key.world_use);
	}

	GSTexture* Find(const std::string& name, std::pair<u8, u8>* const alpha)
	{
		const std::optional<TextureMaker::Made> made = WorldTextures::Process().Find(name);
		if (!made)
			return nullptr;
		*alpha = made->alpha;
		return Create(*made);
	}

	void Ask(const std::string& name, const GSTextureCache::HashCacheKey& key, const GIFRegTEX0& TEX0, const GIFRegTEXA& TEXA)
	{
		WorldTextures& textures = WorldTextures::Process();
		if (textures.IsAsked(name))
			return;
		const GSLocalMemory::psm_t& psm = GSLocalMemory::m_psm[TEX0.PSM];
		const GSVector4i whole(0, 0, 1 << TEX0.TW, 1 << TEX0.TH);
		const GSVector4i blocks(whole.ralign<Align_Outside>(psm.bs));
		const u32 pitch = static_cast<u32>(blocks.width()) * sizeof(u32);
		constexpr size_t ReadAlignment = 32;
		const std::unique_ptr<u8, decltype(&_aligned_free)> read(static_cast<u8*>(_aligned_malloc(static_cast<size_t>(pitch) * blocks.height(), ReadAlignment)), &_aligned_free);
		GSLocalMemory& memory = g_gs_renderer->m_mem;
		psm.rtx(memory, memory.GetOffset(TEX0.TBP0, TEX0.TBW, TEX0.PSM), blocks, read.get(), static_cast<int>(pitch), TEXA);

		const GSDrawingContext& context = *g_gs_renderer->m_context;
		TextureMaker::Texture texture{.width = static_cast<u32>(whole.z), .height = static_cast<u32>(whole.w), .pixels = {}, .use = TextureUse::Of(context.CLAMP, context.TEST)};
		texture.pixels.resize(static_cast<size_t>(texture.width) * texture.height);
		for (u32 row = 0; row < texture.height; row++)
			std::memcpy(texture.pixels.data() + static_cast<size_t>(row) * texture.width, read.get() + static_cast<size_t>(row) * pitch, texture.width * sizeof(u32));
		s_keys.insert_or_assign(name, key);
		textures.Ask(name, std::move(texture));
	}

	void PutIn()
	{
		WorldTextures& textures = WorldTextures::Process();
		if (textures.HasChanged())
			g_texture_cache->RemoveAll(true, false, true);
		std::vector<WorldTextures::Finished> finished = textures.TakeFinished();
		std::ranges::move(finished, std::back_inserter(s_waiting));
		const size_t now = textures.Rests() ? 0 : std::min<size_t>(s_waiting.size(), MostInAFrame);
		for (size_t index = 0; index < now; index++)
		{
			const auto key = s_keys.find(s_waiting[index].name);
			if (key == s_keys.end())
				continue;
			// Kept on the disk for the next time it is seen.
			if (textures.IsOn())
			{
				if (GSTexture* const texture = Create(s_waiting[index].made))
					g_texture_cache->InjectHashCacheTexture(key->second, texture, s_waiting[index].made.alpha);
			}
			s_keys.erase(key);
		}
		s_waiting.erase(s_waiting.begin(), s_waiting.begin() + static_cast<ptrdiff_t>(now));
	}
} // namespace AVPE::WorldTextureCache
