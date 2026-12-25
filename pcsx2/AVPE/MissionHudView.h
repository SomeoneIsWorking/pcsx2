// Draws the PC mission HUD with ImGui. Fork-local.

#pragma once

#include "AVPE/MissionHudLayout.h"

#include "imgui.h"

#include <functional>
#include <optional>

namespace AVPE::MissionHudView
{
	struct State
	{
		// Where the player's cursor is, in window pixels.
		std::optional<NormalizedPoint> cursor;
		std::optional<HudCommand> armed;
		// What the button went down on, while it is down.
		HudTarget held;
		// The selection being dragged, in window pixels.
		std::optional<DisplayRect> drag;
		// The picture of a model, or of this unit of it as it moves; ImTextureID_Invalid without one.
		std::function<ImTextureID(u32 model, u32 unit)> portrait;
	};

	// Into the current ImGui frame; GS thread only.
	void Render(const MissionHudLayout& layout, const MissionHudModel& model, const MissionHudShop& shop, const State& state);
} // namespace AVPE::MissionHudView
