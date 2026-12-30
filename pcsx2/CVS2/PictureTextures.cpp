// Puts the fighters' finer pictures in the place of the tiles that name them. Fork-local.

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
	using cvs2::finer::FinerSet;
	using cvs2::finer::Shade;
	using cvs2::finer::Shades;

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

		// Channel by channel, rounded down.
		constexpr u32 Middle(const u32 first, const u32 second)
		{
			return (first & second) + (((first ^ second) & 0xfefefefe) >> 1);
		}

		// The shades in the live palette. Colour 0 is empty, as is what another palette draws.
		std::array<u32, Shades::Most> Mix(const FinerSet& set, const u32 palette, const u32* const clut)
		{
			std::array<u32, Shades::Most> colours{};
			for (u32 number = 1; number < Shades::Most; number++)
			{
				const Shade& shade = set.AllShades()[number];
				if (shade.palette == palette && shade.first % Colours != 0 && shade.second % Colours != 0)
					colours[number] = Middle(clut[shade.first % Colours], clut[shade.second % Colours]);
			}
			return colours;
		}
	} // namespace

	bool MayBeTag(const GIFRegTEX0& TEX0, const GSTextureCache::SourceRegion& region)
	{
		return TEX0.PSM == PSMT4 && region.HasX() && region.HasY() && region.GetWidth() == static_cast<s32>(Side) && region.GetHeight() == static_cast<s32>(Side);
	}

	GSTexture* Make(const GIFRegTEX0& TEX0, const GIFRegTEXA& TEXA, const GSTextureCache::SourceRegion& region, const u32* const clut, std::pair<u8, u8>* const alpha)
	{
		const std::optional<PictureSwap::Tag> tag = ReadTag(TEX0, TEXA, region.GetRect(1 << TEX0.TW, 1 << TEX0.TH));
		const std::shared_ptr<const FinerSet> set = tag ? PictureSwap::Process().Find(tag->set) : nullptr;
		const std::optional<FinerSet::Picture> picture = set ? set->At(tag->place) : std::nullopt;
		if (!picture)
			return nullptr;

		const std::array<u32, Shades::Most> colours = Mix(*set, tag->palette, clut);
		*alpha = {0, 0};
		for (u32 colour = 1; colour < Colours; colour++)
			alpha->second = std::max(alpha->second, static_cast<u8>(clut[colour] >> 24));

		const std::vector<u8> numbers = set->Pixels(tag->place);
		const int width = picture->width * cvs2::finer::Scale;
		const int height = picture->height * cvs2::finer::Scale;
		std::vector<u32> pixels(static_cast<size_t>(width) * static_cast<size_t>(height));
		std::transform(numbers.begin(), numbers.end(), pixels.begin(), [&colours](const u8 number) { return colours[number]; });
		GSTexture* const texture = g_gs_device->CreateTexture(width, height, 1, GSTexture::Format::Color);
		if (texture)
			texture->Update(GSVector4i(0, 0, width, height), pixels.data(), width * static_cast<int>(sizeof(u32)));
		return texture;
	}
} // namespace CVS2::PictureTextures
