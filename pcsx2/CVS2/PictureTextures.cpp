// Puts the fighters' new drawings in the place of the tiles that name them. Fork-local.

#include "CVS2/PictureTextures.h"

#include "CVS2/PictureSwap.h"
#include "GS/Renderers/Common/GSDevice.h"
#include "GS/Renderers/Common/GSRenderer.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

namespace CVS2::PictureTextures
{
	namespace
	{
		constexpr u32 Side = PictureSwap::TileSide;
		constexpr u32 Colours = 16;

		std::optional<PictureSwap::Tag> ReadTag(const GIFRegTEX0& TEX0, const GIFRegTEXA& TEXA, const GSVector4i& tile)
		{
			const GSLocalMemory::psm_t& psm = GSLocalMemory::m_psm[TEX0.PSM];
			const GSVector4i blocks(tile.ralign<Align_Outside>(psm.bs));
			constexpr int Pitch = 64;
			alignas(32) std::array<u8, static_cast<size_t>(Pitch) * 32> indices;
			if (blocks.width() > Pitch || blocks.height() > static_cast<int>(indices.size()) / Pitch)
				return std::nullopt;
			GSLocalMemory& memory = g_gs_renderer->m_mem;
			psm.rtxP(memory, memory.GetOffset(TEX0.TBP0, TEX0.TBW, TEX0.PSM), blocks, indices.data(), Pitch, TEXA);

			std::array<u8, sizeof(PictureSwap::Tag)> bytes;
			for (u32 byte = 0; byte < bytes.size(); byte++)
			{
				const u32 x = static_cast<u32>(tile.left - blocks.left) + byte * 2 % Side;
				const u32 y = static_cast<u32>(tile.top - blocks.top) + byte * 2 / Side;
				bytes[byte] = static_cast<u8>(indices[y * Pitch + x] | indices[y * Pitch + x + 1] << 4);
			}
			PictureSwap::Tag tag;
			std::memcpy(&tag, bytes.data(), sizeof(tag));
			return tag.name == PictureSwap::TagName ? std::optional(tag) : std::nullopt;
		}
	} // namespace

	bool MayBeTag(const GIFRegTEX0& TEX0, const GSTextureCache::SourceRegion& region)
	{
		return TEX0.PSM == PSMT4 && region.HasX() && region.HasY() && region.GetWidth() == static_cast<s32>(Side) && region.GetHeight() == static_cast<s32>(Side);
	}

	GSTexture* Make(const GIFRegTEX0& TEX0, const GIFRegTEXA& TEXA, const GSTextureCache::SourceRegion& region, const u32* const clut, std::pair<u8, u8>* const alpha)
	{
		const std::optional<PictureSwap::Tag> tag = ReadTag(TEX0, TEXA, region.GetRect(1 << TEX0.TW, 1 << TEX0.TH));
		const std::optional<PicturePack::Picture> picture = tag ? PictureSwap::Process().Pack().At(tag->entry) : std::nullopt;
		if (!picture)
			return nullptr;

		// Colour 0 is empty, as is what another palette draws.
		std::array<u32, 256> colours{};
		const u32 first = tag->palette % Colours * Colours;
		std::copy_n(clut + 1, Colours - 1, colours.begin() + first + 1);
		*alpha = {0, 0};
		for (u32 colour = 1; colour < Colours; colour++)
			alpha->second = std::max(alpha->second, static_cast<u8>(clut[colour] >> 24));

		std::vector<u32> pixels(picture->indices.size());
		std::transform(picture->indices.begin(), picture->indices.end(), pixels.begin(), [&colours](const u8 index) { return colours[index]; });
		const int width = static_cast<int>(picture->width * picture->scale);
		const int height = static_cast<int>(picture->height * picture->scale);
		GSTexture* const texture = g_gs_device->CreateTexture(width, height, 1, GSTexture::Format::Color);
		if (texture)
			texture->Update(GSVector4i(0, 0, width, height), pixels.data(), width * static_cast<int>(sizeof(u32)));
		return texture;
	}
} // namespace CVS2::PictureTextures
