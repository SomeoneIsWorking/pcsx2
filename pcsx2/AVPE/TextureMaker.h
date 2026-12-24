// Makes a finer texture from one of the game's own. Fork-local.

#pragma once

#include "AVPE/BlockCompression.h"
#include "AVPE/PictureNetwork.h"

#include "common/Pcsx2Defs.h"

#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace AVPE
{
	class TextureMaker final
	{
	public:
		using Colour = BlockCompression::Colour;

		static inline constexpr u32 Times = PictureNetwork::Times;
		static inline constexpr u32 SmallestSide = 16;
		static inline constexpr u32 LargestSide = 256;
		// The full size and its halves, down to a quarter of the game's texture. Further ones would mix what lies side by
		// side in a unit's texture.
		static inline constexpr u32 Levels = 5;
		// The game draws what has more alpha than this where it draws leaves; 128 is solid.
		static inline constexpr u8 LeafAlpha = 64;

		struct Texture
		{
			u32 width = 0;
			u32 height = 0;
			std::vector<Colour> pixels;
			// Whether the right side goes on at the left, and the bottom at the top.
			bool repeats_across = true;
			bool repeats_down = true;
		};

		struct Made
		{
			// Of the first level, which each next one halves.
			u32 width = 0;
			u32 height = 0;
			std::pair<u8, u8> alpha{0, 255};
			// BC7, level by level.
			std::vector<u8> blocks;
		};

		explicit TextureMaker(PictureNetwork network)
			: m_network(std::move(network))
		{
		}

		static bool IsWorthIt(u32 width, u32 height);
		static size_t SizeOf(u32 width, u32 height);

		// The first level, before it is packed. Nothing if stop came true.
		std::optional<std::vector<Colour>> Enlarge(const Texture& texture, const std::function<bool()>& stop) const;
		std::optional<Made> Make(const Texture& texture, const std::function<bool()>& stop) const;

	private:
		PictureNetwork m_network;
	};
} // namespace AVPE
