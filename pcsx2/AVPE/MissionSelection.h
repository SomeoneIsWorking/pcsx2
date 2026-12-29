// Which units are selected, and the player's groups of them. Fork-local.

#pragma once

#include "AVPE/EECallShuttle.h"
#include "AVPE/NativeInputCallbacks.h"

#include <array>
#include <vector>

namespace AVPE::MissionSelection
{
	// GfsPointer's virtuals to select nothing and to add one unit.
	inline constexpr u32 DeselectVirtual = 0xB8;
	inline constexpr u32 AddSelectVirtual = 0xFC;
	// When GAvPPointer last selected in a box; another soon after counts as a double-click.
	inline constexpr u32 LastSelectionOffset = 0x1CC;

	struct Owners
	{
		u32 hud = 0;
		u32 pointer = 0;
		u32 player = 0;
		u32 deselect = 0;
		u32 add_select = 0;
	};

	// Host thread. Each waits for the guest to take it.
	void Select(const std::vector<u32>& handles);
	// The selected units join the group's; the selection stays.
	void AddToGroup(const std::vector<u32>& selected, u32 group);
	// The player's units in the picture down to this part of its height.
	void SelectOnScreen(float bottom);

	// All that fight, wherever they are.
	void SelectArmy();

	// The player's list of units: the unit, then the next entry.
	inline constexpr u32 UnitsOffset = 0x4E4;
	inline constexpr u32 EntryUnitOffset = 0x04;
	inline constexpr u32 EntryNextOffset = 0x0C;
	// Four marks for which the guest's own box leaves a unit out, each a byte: the word it is in, and the bits.
	struct Unselectable
	{
		u32 offset;
		u32 mask;
	};
	inline constexpr std::array<Unselectable, 3> UnselectableMarks{{{0x268, 0xFFFF0000}, {0x26C, 0x0000FF00}, {0x888, 0x00FF0000}}};
	// Without what stays where it is, and without those a player would lose by sending them off: what calls or brings the
	// supplies, which are the Queen, the Shrine, the Comm Tech, the Drones and the Atmosphere Processors.
	std::vector<u32> ArmyOf(const NativeInputCallbacks::Access& read, u32 player);

	// The guest calls behind them.
	std::vector<EECallShuttle::Request> SelectCalls(const std::vector<u32>& handles, const Owners& owners);
	std::vector<EECallShuttle::Request> AddToGroupCalls(
		const std::vector<u32>& selected, const std::vector<u32>& members, u32 group, const Owners& owners);
} // namespace AVPE::MissionSelection
