// Draws the PC mission HUD with ImGui. Fork-local.

#pragma once

#include "AVPE/MissionHudLayout.h"

#include <optional>

namespace AVPE::MissionHudView
{
	struct State
	{
		// Where the player's cursor is, in window pixels.
		std::optional<NormalizedPoint> cursor;
		std::optional<HudCommand> armed;
		// The selection being dragged, in window pixels.
		std::optional<DisplayRect> drag;
	};

	// Into the current ImGui frame; GS thread only.
	void Render(const MissionHudLayout& layout, const MissionHudModel& model, const MissionHudShop& shop, const State& state);
} // namespace AVPE::MissionHudView
