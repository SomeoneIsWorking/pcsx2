// The guest picture's resolution, chosen for the window. Fork-local; not for upstream PCSX2.

#pragma once

#include "common/Pcsx2Defs.h"

#include <algorithm>

namespace AVPE::RenderScale
{
	inline constexpr u32 GuestWidth = 640;
	inline constexpr u32 GuestHeight = 448;
	inline constexpr u32 Maximum = 8;

	// The smallest whole multiple of the guest's picture that covers the surface both ways. The picture is stretched over
	// the whole of a wide window, so its width has to do for all of it.
	constexpr u32 ForSurface(const u32 width, const u32 height)
	{
		const u32 across = (width + GuestWidth - 1) / GuestWidth;
		const u32 down = (height + GuestHeight - 1) / GuestHeight;
		return std::clamp(std::max(across, down), 1u, Maximum);
	}
} // namespace AVPE::RenderScale
