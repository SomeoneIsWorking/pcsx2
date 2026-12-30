// The new drawings of the fighters' pictures. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <optional>
#include <span>
#include <string>

namespace CVS2
{
	// A file made by the port's tools (`port/picture_pack.py`). A drawing holds numbers of shades made of the game's palette, so the
	// colours stay the game's: each costume, flash and fade works on them.
	class PicturePack final
	{
	public:
		// The even mix of two colours of a palette, or one of them when both are the same.
		struct Shade
		{
			u8 palette;
			u8 first;
			u8 second;
			u8 unused;
		};
		static_assert(sizeof(Shade) == 4);
		static constexpr u32 Shades = 256;

		struct Picture
		{
			// In the game's pixels, from the fighter's origin.
			s16 left;
			s16 top;
			u16 width;
			u16 height;
			// A bit for each palette its pixels use.
			u32 palettes;
			u32 scale;
			// What the pixels' numbers mean; 0 is empty.
			std::span<const Shade, Shades> shades;
			// Rows from the top, a byte a pixel.
			std::span<const u8> pixels;
		};

		PicturePack() = default;
		~PicturePack();
		PicturePack(const PicturePack&) = delete;
		PicturePack& operator=(const PicturePack&) = delete;

		// Why the file cannot be used, or nothing. Its drawings are read from the disk as they are needed.
		std::optional<std::string> Open(const std::string& path);

		// The place of the pictures and of the palettes in the game's sprite set tell the fighter: they differ for each.
		std::optional<u32> Find(u32 pictures_at, u32 palettes_at, u32 number) const;
		std::optional<Picture> At(u32 entry) const;
		// How many pixels stand for one of the game's, along a side; 1 without a file.
		u32 Scale() const { return m_scale; }

	private:
		void Close();

		std::span<const u8> m_file;
		u32 m_sets = 0;
		u32 m_pictures = 0;
		u32 m_scale = 1;
	};
} // namespace CVS2
