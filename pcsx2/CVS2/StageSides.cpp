// How far each stage goes on past the sides of the original picture. Fork-local.

#include "CVS2/StageSides.h"

#include "common/Pcsx2Defs.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace CVS2::StageSides
{
	namespace
	{
		// The camera's places, from its left end to its right one.
		constexpr float CameraEnd = 192.0f;
		constexpr size_t Places = 9;

		struct Stage
		{
			// The most columns at each side that leave no hole at any of the places, when the frame is moved so many to the right there.
			int margin;
			std::array<int, Places> shift;
		};
		// Measured in the running game (docs/port.md, "The wide picture").
		constexpr std::array<Stage, 11> Stages{{
			// night festival
			{227, {{5, 3, 2, 1, 0, 0, 0, 0, 0}}},
			// Chinese hall
			{97, {{32, 17, 7, 0, -8, -18, -23, -36, -59}}},
			// desert
			{31, {{4, 3, 2, 1, 0, -1, -2, -3, -2}}},
			// windmills
			{89, {{-1, -1, -2, -3, -5, -9, -15, -25, -43}}},
			// London
			{50, {{2, 3, 4, 7, 12, 20, 34, 5, -23}}},
			// ice
			{49, {{39, 22, 12, 6, 2, -1, -5, -10, -18}}},
			// rooftop
			{79, {{73, 56, 38, 21, 7, -4, -17, -34, -51}}},
			// ring
			{40, {{17, 14, 15, 13, 10, 7, 7, 6, 6}}},
			// castle roof
			{83, {{49, 36, 24, 12, 0, -12, -24, -37, -49}}},
			// burning city
			{41, {{4, 2, 1, 0, -1, -2, -4, -8, -14}}},
			// training
			{255, {}},
		}};
	} // namespace

	WideFrame Fit(const int margin, const int stage, const float camera)
	{
		if (stage < 0 || static_cast<size_t>(stage) >= Stages.size())
			return {.margin = margin};
		const Stage& sides = Stages[stage];
		const float place = (std::clamp(camera, -CameraEnd, CameraEnd) + CameraEnd) / (2.0f * CameraEnd) * static_cast<float>(Places - 1);
		const size_t before = std::min(static_cast<size_t>(place), Places - 2);
		const float shift = std::lerp(static_cast<float>(sides.shift[before]), static_cast<float>(sides.shift[before + 1]), place - static_cast<float>(before));
		// A narrower frame leaves room at both sides, so it has to move so much less.
		const int fitting = std::min(margin, sides.margin);
		const float moved = std::copysign(std::max(std::abs(shift) - static_cast<float>(sides.margin - fitting), 0.0f), shift);
		return {.margin = fitting, .shift = static_cast<int>(std::lround(moved))};
	}
} // namespace CVS2::StageSides
