// The PC mission HUD's colours and shapes for each faction. Fork-local.

#pragma once

#include "AVPE/MissionHudModel.h"

#include "imgui.h"

namespace AVPE
{
	struct MissionHudTheme
	{
		// Of the boxes, and of the bar's upper edge.
		enum class Shape : u8
		{
			// Two corners cut off, over a riveted plate.
			Plate,
			// All corners cut off, over a row of blades.
			Blade,
			// Round, over ribs.
			Bone,
		};

		Shape shape;
		ImU32 panel;
		ImU32 cell;
		ImU32 empty;
		ImU32 hot;
		ImU32 line;
		ImU32 empty_line;
		ImU32 lit;
		ImU32 text;
		ImU32 dim;
		// What is chosen, and what comes from the enemy or cannot be had.
		ImU32 accent;
		ImU32 bad;
		ImU32 price;
		ImU32 hint;

		static const MissionHudTheme& Of(HudFaction faction);
	};
} // namespace AVPE
