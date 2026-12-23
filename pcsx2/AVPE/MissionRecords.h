// What the console's own menus note down about the player's orders. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeProfileName.h"

#include <array>
#include <mutex>
#include <optional>

namespace AVPE
{
	// The tutorials wait for these notes, and the PC's orders do not pass through the menus that write them.
	class MissionRecords final
	{
	public:
		using Guest = NativeProfileName::Guest;
		using Place = std::array<float, 3>;

		// GAvPCamera: where the minimap sent it last.
		static inline constexpr u32 CameraJumpOffset = 0x22C;
		// GInGameMenu. The byte says that the order card is up.
		static inline constexpr u32 OrdersSeenOffset = 0x293;
		// When units were added to the selection, how many, and how many there were.
		static inline constexpr u32 AddedTimeOffset = 0x2A0;
		static inline constexpr u32 AddedCountOffset = 0x2A4;
		static inline constexpr u32 AddedToOffset = 0x2A8;
		static inline constexpr u32 RouteTimeOffset = 0x2C8;
		static inline constexpr u32 RouteCountOffset = 0x2CC;
		static inline constexpr u32 GatherTimeOffset = 0x2D0;
		static inline constexpr u32 GatherFromOffset = 0x2D4;
		static inline constexpr u32 GatherToOffset = 0x2E0;
		static inline constexpr u32 ShopTimeOffset = 0x2F8;
		// GAvPPointer's list of selected units.
		static inline constexpr u32 SelectionOffset = 0x1B0;

		static void CameraJumped(const Guest& guest, const Place& place);
		static void RouteSent(const Guest& guest, u32 places);
		static void GatherSent(const Guest& guest, const Place& from, const std::optional<Place>& to);
		static void ShopOpened(const Guest& guest);

		// A Shift click or box is on its way to the guest.
		void ExpectAdded();
		// EE thread, once a frame.
		void Step(const Guest& guest, bool orders_seen);

		static MissionRecords& Process();

	private:
		// Frames the guest gets to change the selection.
		static constexpr u32 Patience = 30;

		std::mutex m_mutex;
		u32 m_expected = 0;
		u32 m_selected = 0;
		bool m_orders_seen = false;
	};
} // namespace AVPE
