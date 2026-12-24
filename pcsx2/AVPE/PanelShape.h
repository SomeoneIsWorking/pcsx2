// The outlines of the game's flat panels, from its triangles, and the drawings made of them. Fork-local.

#pragma once

#include "common/Pcsx2Types.h"

#include <span>
#include <string>
#include <vector>

namespace AVPE
{
	struct PanelShape
	{
		struct Point
		{
			float x = 0.0f;
			float y = 0.0f;
		};

		// A corner of a triangle strip.
		struct Vertex
		{
			Point place;
			// The third of a triangle, with the two before it.
			bool ends_triangle = false;
		};

		// Window pixels for the shape's own units.
		struct Scale
		{
			float x = 1.0f;
			float y = 1.0f;
		};

		using Loop = std::vector<Point>;

		// What a drawing of a shape is for. All but the sheens are white, to be tinted.
		enum class Part : u8
		{
			// The ground of what is chosen, or of a panel that has no other.
			Body,
			// Light from above over a panel, dark towards its foot.
			Sheen,
			ChosenSheen,
			Rim,
			ChosenRim,
		};

		struct Drawing
		{
			std::string svg;
			// Of its upper left corner, from the shape's origin in pixels.
			int left = 0;
			int top = 0;
		};

		// Closed; a hole is a loop inside another.
		std::vector<Loop> loops;

		// Edges that belong to one triangle only.
		static PanelShape Of(std::span<const Vertex> vertices);
		// With the frame's line inside it; the right end is round when `tab`.
		static PanelShape Box(float width, float height, float corner, float line, bool tab);

		Point Size() const;
		Drawing Draw(Part part, Scale scale) const;
	};
} // namespace AVPE
