// Packs pictures into BC7 blocks, which every desktop graphics card reads as they are. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <array>
#include <span>
#include <vector>

namespace AVPE::BlockCompression
{
	inline constexpr u32 BlockPixels = 4;
	inline constexpr u32 BlockBytes = 16;

	using Colour = std::array<u8, 4>;

	inline constexpr u32 RowBytes(const u32 width) { return (width + BlockPixels - 1) / BlockPixels * BlockBytes; }
	inline constexpr u32 PictureBytes(const u32 width, const u32 height) { return RowBytes(width) * ((height + BlockPixels - 1) / BlockPixels); }

	std::array<u8, BlockBytes> PackBlock(const std::array<Colour, BlockPixels * BlockPixels>& pixels);
	std::array<Colour, BlockPixels * BlockPixels> UnpackBlock(const std::array<u8, BlockBytes>& block);

	// Appends the picture's blocks, row by row.
	void Pack(std::span<const Colour> pixels, u32 width, u32 height, std::vector<u8>* blocks);
} // namespace AVPE::BlockCompression
