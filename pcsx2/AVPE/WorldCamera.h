// Where the game's camera stands, for what is drawn over its picture. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <array>
#include <optional>

namespace AVPE
{
	// The camera of a mission, in the units and directions of the world, whose third axis is up: turning goes around it.
	struct WorldCamera
	{
		using Direction = std::array<float, 3>;
		// The window the world is drawn in keeps its matrix from the world to the screen here.
		static inline constexpr u32 WorldToClip = 0x003C66A0 + 0xC0;

		Direction right{};
		// Down the picture.
		Direction down{};
		Direction forward{};
		// How many half pictures a thing as wide as it is far away covers.
		float zoom_across = 0.0f;
		float zoom_down = 0.0f;

		// From the guest's row-vector matrix; nothing for one that is not a camera's.
		static std::optional<WorldCamera> FromMatrix(const std::array<float, 16>& matrix);
		// The game's own now, or one like a mission's while there is none, as in a recording.
		static WorldCamera Now();

		// A direction in the world as the camera sees it: right, down the screen and away.
		Direction Seen(const Direction& world) const;
	};
} // namespace AVPE
