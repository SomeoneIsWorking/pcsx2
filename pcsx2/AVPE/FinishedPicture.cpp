// A copy of the picture that the window is given, with all that is drawn over the game. Fork-local.

#include "AVPE/FinishedPicture.h"

#include <cstring>
#include <utility>

namespace AVPE
{
	void FinishedPicture::Give(const u8* const rows, const u32 pitch, const u32 width, const u32 height, const bool blue_lowest)
	{
		Picture picture{width, height, std::vector<u32>(size_t{width} * height)};
		for (u32 y = 0; y < height; y++)
			std::memcpy(&picture.pixels[size_t{y} * width], rows + size_t{y} * pitch, size_t{width} * sizeof(u32));
		for (u32& pixel : picture.pixels)
		{
			if (blue_lowest)
				pixel = (pixel & 0x0000FF00) | ((pixel >> 16) & 0xFF) | ((pixel & 0xFF) << 16);
			pixel |= 0xFF000000; // a window is not seen through
		}
		for (const Taker& taker : std::exchange(m_takers, {}))
			taker(picture);
	}

	FinishedPicture& FinishedPicture::Process()
	{
		static FinishedPicture process;
		return process;
	}
} // namespace AVPE
