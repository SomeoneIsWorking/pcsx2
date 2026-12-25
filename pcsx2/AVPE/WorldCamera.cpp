// Where the game's camera stands, for what is drawn over its picture. Fork-local.

#include "AVPE/WorldCamera.h"

#include "Memory.h"

#include <cmath>
#include <cstring>

namespace AVPE
{
	namespace
	{
		constexpr float Close = 0.02f;

		float Dot(const WorldCamera::Direction& a, const WorldCamera::Direction& b)
		{
			return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
		}

		// Its length, and it made one long.
		float Normalize(WorldCamera::Direction* const direction)
		{
			const float length = std::sqrt(Dot(*direction, *direction));
			for (float& part : *direction)
				part /= length;
			return length;
		}
	} // namespace

	std::optional<WorldCamera> WorldCamera::FromMatrix(const std::array<float, 16>& matrix)
	{
		const auto column = [&matrix](const u32 index) { return Direction{matrix[index], matrix[4 + index], matrix[8 + index]}; };
		WorldCamera camera{.right = column(0), .down = column(1), .forward = column(3)};
		const float away = Normalize(&camera.forward);
		camera.zoom_across = Normalize(&camera.right);
		camera.zoom_down = Normalize(&camera.down);
		// Written so that a number that is none fails too.
		const bool square = std::abs(Dot(camera.right, camera.down)) < Close && std::abs(Dot(camera.right, camera.forward)) < Close &&
		                    std::abs(Dot(camera.down, camera.forward)) < Close;
		if (!square || !(std::abs(away - 1.0f) < Close) || !(camera.zoom_across > 0.1f && camera.zoom_across < 20.0f) || !(camera.zoom_down > 0.1f && camera.zoom_down < 20.0f))
			return std::nullopt;
		return camera;
	}

	WorldCamera WorldCamera::Now()
	{
		// As a mission begins.
		static WorldCamera s_last{.right = {1.0f, 0.0f, 0.0f}, .down = {0.0f, 0.781f, -0.625f}, .forward = {0.0f, -0.625f, -0.781f}, .zoom_across = 2.93f, .zoom_down = 5.208f};
		if (!eeMem)
			return s_last;
		std::array<float, 16> matrix;
		std::memcpy(matrix.data(), &eeMem->Main[WorldToClip], sizeof(matrix));
		if (const std::optional<WorldCamera> camera = FromMatrix(matrix))
			s_last = *camera;
		return s_last;
	}

	WorldCamera::Direction WorldCamera::Seen(const Direction& world) const
	{
		return {Dot(world, right), Dot(world, down), Dot(world, forward)};
	}
} // namespace AVPE
