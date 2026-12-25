// The full screen passes over the game's 3D world, as the graphics device runs them. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <array>
#include <span>

class GSTexture;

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
		// What shines before the see-through part of the world, and how far away it is.
		ShinesBefore,
		// Few small patches of what shines since, as lamps.
		Lamps,
		LampLight,
		PutGlow,
		Count,
	};
	// Pictures a pass reads.
	static inline constexpr size_t MostWorldPictures = 4;

	// The shader's push constants.
	struct WorldConstants
	{
		std::array<float, 2> depth_to_nearness{};
		std::array<float, 2> centre{};
		std::array<float, 2> focal{};
		float smaller = 1.0f;
		float shade_strength = 0.0f;
		// To the light, or for the lamps up in the world.
		std::array<float, 3> light{};
		float shadow_strength = 0.0f;
		std::array<float, 2> texel{};
		std::array<float, 2> blur{};
		float glow_strength = 0.0f;
		float range_strength = 0.0f;
		float lamp_strength = 0.0f;
	};
	static_assert(sizeof(WorldConstants) == 76);
} // namespace AVPE
