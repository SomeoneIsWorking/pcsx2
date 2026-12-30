// Gives the connected controllers to the game's players.
#pragma once

#include "pcsx2/Input/InputManager.h"

#include "common/Pcsx2Defs.h"

#include <string>
#include <string_view>
#include <vector>

namespace AVPE
{
	// The game's thread, once it runs.
	class HostControllers final
	{
	public:
		// Before the start. With one player every controller is his; with two each has his own, in the order they are connected.
		void SetPlayers(u32 players) { m_seats.assign(players, {}); }

		void Bind(std::string_view identifier) { Bind(identifier, InputManager::GetGenericBindingMapping(identifier)); }
		// Its buttons go beside those the player already has.
		void Bind(std::string_view identifier, const InputManager::GenericInputBindingMapping& buttons);
		void Release(std::string_view identifier);

		static HostControllers& Process();

	private:
		// By player, the controller he has; unused with one player.
		std::vector<std::string> m_seats{1};
	};
} // namespace AVPE
