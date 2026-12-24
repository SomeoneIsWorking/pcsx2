// The full screen passes over the game's 3D world, as the graphics device runs them. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <array>

namespace AVPE
{
	// In resources/shaders/vulkan/world.glsl.
	enum class WorldPass : u8
	{
		Distance,
		Shade,
		Soften,
		PutShade,
		Bright,
		Blur,
		PutGlow,
		Count,
	};

	// The shader's push constants.
	struct WorldConstants
	{
		std::array<float, 2> depth_to_nearness{};
		std::array<float, 2> centre{};
		std::array<float, 2> focal{};
		float smaller = 1.0f;
		float shade_strength = 0.0f;
		std::array<float, 3> light{};
		float shadow_strength = 0.0f;
		std::array<float, 2> texel{};
		std::array<float, 2> blur{};
		float glow_strength = 0.0f;
		float range_strength = 0.0f;
	};
	static_assert(sizeof(WorldConstants) == 72);
} // namespace AVPE
