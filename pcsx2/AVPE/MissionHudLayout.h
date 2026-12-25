// The orders and the places of everything on the PC mission HUD. Fork-local.

#pragma once

#include "AVPE/MissionHudModel.h"
#include "AVPE/MissionHudShop.h"
#include "AVPE/MissionHudSpecials.h"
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
		Stop,
		Gather,
		Special,
		// What the special order is while a controller's L1 is held.
		ShiftedSpecial,
		Reinforce,
	};

	struct HudCommandInfo
	{
		HudCommand command;
		// Unless the player chose another, see KeyBindings.
		char default_key;
		// Column and row in the order grid.
		u8 column;
		u8 row;
		// Waits for a click on the ground or on a unit.
		bool placed;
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
			// Of the shop: a unit to buy, its upgrade, a chosen unit and the two buttons.
			Offer,
			Upgrade,
			Chosen,
			Send,
			Close,
		};
		Kind kind = Kind::None;
		// The unit's, group's or shop item's index, or the order's in Commands().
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
		static inline constexpr u32 LargeRows = 2;

		float scale = 1.0f;
		DisplayRect bar;
		// The frame's caps rise over it, see RiseAt. The room for the minimap, and the part of it the guest fills.
		DisplayRect map_room;
		DisplayRect minimap;
		// The room between the caps, and what is shown in it.
		DisplayRect well;
		DisplayRect selection;
		DisplayRect resources;
		// How high the frame stands over the bar's upper edge at a place across it: its caps and what runs between them.
		float RiseAt(float x) const;
		std::vector<DisplayRect> units;
		// Empty for a row the larger ones leave no room for.
		std::array<DisplayRect, Columns * Rows> cells{};
		// Empty for a group nobody is in.
		std::array<DisplayRect, 4> groups{};

		// While the shop is open: its items in the order grid, a unit's upgrade in its tile's corner, and the
		// chosen units with the two buttons in place of the selection. Empty for what is not offered.
		std::vector<DisplayRect> offers;
		std::vector<DisplayRect> upgrades;
		std::array<DisplayRect, MissionHudShop::MostUnits> chosen{};
		DisplayRect send;
		DisplayRect close;

		static MissionHudLayout Make(const DisplayRect& display, const MissionHudModel& model, const MissionHudShop& shop = {});
		HudTarget At(float x, float y, const MissionHudModel& model) const;

		static std::span<const HudCommandInfo> Commands();
		static const HudCommandInfo& Info(HudCommand command);
		// The shop's keys lie on the keyboard as the grid does on the screen.
		static char CellKey(u32 cell);
		// Shift asks for the unit's upgrade.
		HudTarget ForShopKey(char key, bool shift) const;
		// Whether this order can be given now.
		static bool Offers(const MissionHudModel& model, HudCommand command);
		// What the button that opens the shop says to this faction.
		static HudSpecialInfo Shop(HudFaction faction);
		static const char* GatherHint(HudFaction faction);
		const DisplayRect& Cell(const HudCommandInfo& info) const { return cells[info.row * Columns + info.column]; }

		// Along the upper edge of a unit's picture, one for each group it is in.
		static std::vector<DisplayRect> GroupMarks(const DisplayRect& tile, size_t count, float scale);
		// A short name for the unit's class.
		static const char* UnitName(u32 vtable);

	private:
		// The caps' feet, and the theme they are of.
		float left_foot = 0.0f;
		float right_foot = 0.0f;
		HudFaction faction = HudFaction::Marines;

		void PlaceShop(const MissionHudShop& shop);
	};
} // namespace AVPE
