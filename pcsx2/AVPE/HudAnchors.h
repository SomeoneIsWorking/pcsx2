// Which side of a wide window each piece of AVP:E's mission screens belongs to. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"

#include "common/Pcsx2Defs.h"

#include <functional>
#include <optional>
#include <vector>

namespace AVPE
{
	// The controller's HUD and the Dropship Uplink are laid out for 4:3. In a wide window their left
	// pieces go to its left edge and their right ones to its right edge. Any other screen stays in the middle.
	class HudAnchors final
	{
	public:
		enum class Side : u8
		{
			Left,
			Middle,
			Right,
		};

		static inline constexpr float GuestMiddle = 320.0f;
		static inline constexpr u32 PlaceOffset = 0x1C0;
		static inline constexpr u32 LabelPlaceOffset = 0x1B4;

		using Read = std::function<bool(u32, void*, u32)>;

		// The items on the screen now.
		static HudAnchors Capture(const Read& read, bool controller);

		// False while nothing is spread.
		bool Any() const { return !m_items.empty(); }
		// The side of a node's item; nothing when it has none, or stands for the whole screen.
		std::optional<Side> SideOf(u32 node) const;
		static Side SideAt(float flat_x) { return flat_x < GuestMiddle ? Side::Left : Side::Right; }

	private:
		struct Item
		{
			u32 address;
			std::optional<Side> picture;
			std::optional<Side> label;
		};

		// By address.
		std::vector<Item> m_items;
	};
} // namespace AVPE
