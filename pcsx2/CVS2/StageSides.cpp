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
			{239, {{16, 13, 11, 10, 10, 9, 9, 7, 5}}},
			// Chinese hall
			{139, {{70, 33, 3, -19, -23, -25, -31, -43, -62}}},
			// desert
			{32, {{4, 3, 2, 1, 0, -1, -2, -3, -3}}},
			// windmills
			{90, {{0, -1, -1, -3, -5, -9, -17, -28, -43}}},
			// London
			{51, {{3, 5, 9, 15, 23, 32, 34, 6, -23}}},
			// ice
			{50, {{39, 25, 14, 7, 3, -1, -6, -11, -18}}},
			// rooftop
			{80, {{73, 56, 38, 21, 7, -5, -18, -34, -51}}},
			// ring
			{75, {{-10, -13, -15, -18, -20, -23, -26, -28, -31}}},
			// castle roof
			{84, {{49, 36, 24, 12, 0, -12, -24, -37, -49}}},
			// burning city
			{42, {{4, 2, 1, 0, -1, -3, -5, -9, -14}}},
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
