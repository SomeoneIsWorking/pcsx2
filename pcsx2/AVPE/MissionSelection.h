// Which units are selected, and the player's groups of them. Fork-local.

#pragma once

#include "AVPE/EECallShuttle.h"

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

	// The guest calls behind them.
	std::vector<EECallShuttle::Request> SelectCalls(const std::vector<u32>& handles, const Owners& owners);
	std::vector<EECallShuttle::Request> AddToGroupCalls(
		const std::vector<u32>& selected, const std::vector<u32>& members, u32 group, const Owners& owners);
} // namespace AVPE::MissionSelection
