// The PC mission HUD's colours and shapes for each faction. Fork-local.

#pragma once

#include "AVPE/MissionHudModel.h"

#include "imgui.h"

#include <array>

namespace AVPE
{
	struct MissionHudTheme
	{
		// Of the pictures drawn here, as what brings the reinforcements.
		enum class Shape : u8
		{
			Plate,
			Blade,
			Bone,
		};

		// How far the caps at the bar's two ends rise over it: a distance outwards from the cap's foot, and the height
		// there. The last height holds from there on.
		struct CapPoint
		{
			float out;
			float rise;
		};

		Shape shape;
		// Of the drawings, under hud/ in the resources.
		const char* folder;
		// Where the left cap ends on the bar's edge, from the picture's left, and the right one, before the order grid.
		float left_foot;
		float right_foot;
		std::array<CapPoint, 4> cap;
		// What runs along the bar between the caps stands this high over it.
		float ridge;
		// Behind the portraits, no part over 0x7F: the guest clears a layer to no more.
		ImU32 ground;
		ImU32 panel;
		ImU32 cell;
		ImU32 hot;
		ImU32 line;
		ImU32 lit;
		ImU32 text;
		ImU32 dim;
		// What is chosen, and what comes from the enemy or cannot be had.
		ImU32 accent;
		ImU32 bad;
		ImU32 price;
		// Of the game's own menu panels: the ground and the frame's line.
		ImU32 menu_ground;
		ImU32 menu_rim;

		static const MissionHudTheme& Of(HudFaction faction);
		// How high a cap stands this far outwards from its foot; 0 before it.
		float CapRise(float out) const;
	};
} // namespace AVPE
