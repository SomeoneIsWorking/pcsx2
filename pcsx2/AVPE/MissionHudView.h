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
	};

	// Into the current ImGui frame; GS thread only.
	void Render(const MissionHudLayout& layout, const MissionHudModel& model, const State& state);
} // namespace AVPE::MissionHudView
