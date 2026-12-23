// The guest picture's resolution, chosen for the window. Fork-local; not for upstream PCSX2.

#pragma once

#include "common/Pcsx2Defs.h"

#include <algorithm>

namespace AVPE::RenderScale
{
	inline constexpr u32 GuestHeight = 448;
	inline constexpr u32 Maximum = 8;

	// The smallest whole multiple of the guest's height that fills the surface.
	constexpr u32 ForSurfaceHeight(const u32 height)
	{
		return std::clamp((height + GuestHeight - 1) / GuestHeight, 1u, Maximum);
	}
} // namespace AVPE::RenderScale
