// The line on which depth and nearness of a frame's world lie. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <optional>

namespace AVPE
{
	// The game's depth grows evenly with one over the distance. Where the line lies changes with the camera, so it is laid through the
	// corners of the ground, by the least squares: two corners alone would do if all were exact, but the game often gives a corner the Q of the one before.
	class DepthLine
	{
	public:
		struct Line
		{
			// nearness = (depth - offset) * factor
			float offset = 0.0f;
			float factor = 0.0f;
		};

		void See(const double depth, const double nearness)
		{
			m_count += 1.0;
			const double depth_away = depth - m_depth;
			m_depth += depth_away / m_count;
			m_nearness += (nearness - m_nearness) / m_count;
			m_depth_square += depth_away * (depth - m_depth);
			m_both += depth_away * (nearness - m_nearness);
		}

		// Nothing while all corners are at one depth.
		std::optional<Line> Get() const
		{
			if (!(m_depth_square > 0.0) || !(m_both > 0.0))
				return std::nullopt;
			const double factor = m_both / m_depth_square;
			return Line{.offset = static_cast<float>(m_depth - m_nearness / factor), .factor = static_cast<float>(factor)};
		}

	private:
		double m_count = 0.0;
		double m_depth = 0.0;
		double m_nearness = 0.0;
		double m_depth_square = 0.0;
		double m_both = 0.0;
	};
} // namespace AVPE
