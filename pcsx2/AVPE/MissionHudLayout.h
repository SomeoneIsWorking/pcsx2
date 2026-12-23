// The orders and the places of everything on the PC mission HUD. Fork-local.

#pragma once

#include "AVPE/MissionHudModel.h"
#include "AVPE/PresentedDisplay.h"

#include <array>
#include <span>
#include <vector>

namespace AVPE
{
	enum class HudCommand : u8
	{
		Move,
		Attack,
		Patrol,
		Follow,
		Waypoints,
		Aggressive,
		Defensive,
		StandGround,
		NoAttack,
		Special,
	};

	struct HudCommandInfo
	{
		HudCommand command;
		char key;
		// Column and row in the order grid.
		u8 column;
		u8 row;
		// Waits for a click on the ground or on a unit.
		bool placed;
		const char* title;
		const char* hint;
	};

	// A unit's special order, by the CRC of its item's name.
	struct HudSpecialInfo
	{
		u32 name;
		const char* title;
		const char* hint;
	};

	struct HudTarget
	{
		enum class Kind : u8
		{
			None,
			// On the bar, but on nothing that answers.
			Bar,
			Minimap,
			Unit,
			Order,
			Group,
		};
		Kind kind = Kind::None;
		// The unit's or group's index, or the order's in Commands().
		u32 index = 0;

		bool operator==(const HudTarget&) const = default;
	};

	// Everything in window pixels. One bar along the picture's bottom: the minimap, the
	// selected units, the order grid and the player's resources, with the group tabs on top.
	struct MissionHudLayout
	{
		// Units of a 720-line picture.
		static inline constexpr float DesignHeight = 720.0f;
		static inline constexpr u32 Columns = 5;
		static inline constexpr u32 Rows = 3;

		float scale = 1.0f;
		DisplayRect bar;
		// The room for the minimap, and the part of it the guest fills.
		DisplayRect map_room;
		DisplayRect minimap;
		DisplayRect selection;
		DisplayRect resources;
		std::vector<DisplayRect> units;
		std::array<DisplayRect, Columns * Rows> cells{};
		// Empty for a group nobody is in.
		std::array<DisplayRect, 4> groups{};

		static MissionHudLayout Make(const DisplayRect& display, const MissionHudModel& model);
		HudTarget At(float x, float y, const MissionHudModel& model) const;

		static std::span<const HudCommandInfo> Commands();
		static const HudCommandInfo& Info(HudCommand command);
		static const HudCommandInfo* ForKey(char key);
		// Whether the selection takes this order now.
		static bool Offers(const MissionHudModel& model, HudCommand command);
		static const HudSpecialInfo& Special(u32 name);
		const DisplayRect& Cell(const HudCommandInfo& info) const { return cells[info.row * Columns + info.column]; }

		// A short name for the unit's class.
		static const char* UnitName(u32 vtable);
	};
} // namespace AVPE
