// A colour the game lays over what it has drawn. Fork-local.

#pragma once

#include "imgui.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace AVPE
{
	// At a strength of 1 nothing below it is seen.
	struct Veil
	{
		std::array<float, 3> colour{};
		float strength = 0.0f;

		// With another one on top.
		Veil Under(const Veil& other) const
		{
			const float of_both = other.strength + strength * (1.0f - other.strength);
			if (of_both <= 0.0f)
				return {};
			Veil both{.strength = of_both};
			for (size_t part = 0; part < colour.size(); part++)
				both.colour[part] = std::lerp(colour[part], other.colour[part], other.strength / of_both);
			return both;
		}

		// The game's picture below has the veil already. Black takes light from what is drawn over it; a colour cannot be added to
		// a picture's dark parts, so what is drawn gives way to it instead.
		ImU32 Over(const ImU32 packed) const
		{
			constexpr float Black = 1.0f / 255.0f;
			ImVec4 parts = ImGui::ColorConvertU32ToFloat4(packed);
			const float left = 1.0f - std::min(strength, 1.0f);
			if (std::ranges::max(colour) < Black)
				parts = {parts.x * left, parts.y * left, parts.z * left, parts.w};
			else
				parts.w *= left;
			return ImGui::ColorConvertFloat4ToU32(parts);
		}

		// Over what was drawn from this vertex of the list on.
		void Lay(ImDrawList* const draw, const int first_vertex) const
		{
			if (strength <= 0.0f)
				return;
			for (int vertex = first_vertex; vertex < draw->VtxBuffer.Size; vertex++)
				draw->VtxBuffer[vertex].col = Over(draw->VtxBuffer[vertex].col);
		}
	};
} // namespace AVPE
