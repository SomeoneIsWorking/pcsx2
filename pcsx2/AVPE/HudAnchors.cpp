// Which side of a wide window each piece of AVP:E's mission screens belongs to. Fork-local.

#include "AVPE/HudAnchors.h"

#include "AVPE/GuestObjects.h"
#include "AVPE/MissionHudModel.h"
#include "AVPE/NativeDrawnItems.h"

#include <algorithm>
#include <array>

namespace AVPE
{
	namespace
	{
		constexpr size_t MaxItems = 256;
		// No menu item is larger, and an item's nodes lie within it.
		constexpr u32 LargestItem = 0xA80;
		constexpr u32 LabelNodeEnd = NativeDrawnItems::LabelNodeOffset + 0x6C;

		bool ReadWord(const HudAnchors::Read& read, const u32 address, u32* const value)
		{
			return read(address, value, sizeof(*value));
		}

		std::optional<HudAnchors::Side> ReadSide(const HudAnchors::Read& read, const u32 address)
		{
			std::array<float, 2> place{};
			// A piece at the corner is a picture of several panels, or has its place in its own shape.
			if (!read(address, place.data(), sizeof(place)) || (place[0] == 0.0f && place[1] == 0.0f))
				return std::nullopt;
			return HudAnchors::SideAt(place[0]);
		}
	} // namespace

	HudAnchors HudAnchors::Capture(const Read& read, const bool controller)
	{
		HudAnchors anchors;
		u32 hud = 0;
		u32 menu = 0;
		u32 vtable = 0;
		if (!ReadWord(read, MissionHudModel::HudInstance, &hud) || !GuestObjects::IsPlausibleAddress(hud) ||
			!ReadWord(read, hud + MissionHudModel::CurrentMenuOffset, &menu) || !GuestObjects::IsPlausibleAddress(menu) ||
			!ReadWord(read, menu, &vtable))
		{
			return anchors;
		}
		const bool mission = vtable == Symbol::__vt__9GMarineUI || vtable == Symbol::__vt__8GAlienUI || vtable == Symbol::__vt__11GPredatorUI;
		if (vtable != Symbol::__vt__13GOrderingMenu && !(mission && controller))
			return anchors;

		std::vector<u32> pending{menu};
		while (!pending.empty() && anchors.m_items.size() < MaxItems)
		{
			const u32 item = pending.back();
			pending.pop_back();
			u32 child = 0;
			u32 next = 0;
			if (!GuestObjects::IsPlausibleAddress(item) || !ReadWord(read, item, &vtable) ||
				!ReadWord(read, item + MissionHudModel::FirstChildOffset, &child) ||
				!ReadWord(read, item + MissionHudModel::NextSiblingOffset, &next))
			{
				continue;
			}
			if (next != 0 && item != menu)
				pending.push_back(next);
			if (child != 0)
				pending.push_back(child);
			Item entry{item, ReadSide(read, item + PlaceOffset), ReadSide(read, item + LabelPlaceOffset)};
			if (vtable == Symbol::__vt__21GScrollingTextDisplay)
			{
				// The mission's messages.
				entry.picture = entry.label = Side::Middle;
			}
			else if (vtable == Symbol::__vt__20GNonCursorableButton || vtable == Symbol::__vt__21GOrderingSelectButton)
			{
				// The Uplink's four keys stay together, by the payload they work on.
				entry.picture = entry.label = Side::Right;
			}
			anchors.m_items.push_back(entry);
		}
		std::ranges::sort(anchors.m_items, {}, &Item::address);
		return anchors;
	}

	std::optional<HudAnchors::Side> HudAnchors::SideOf(const u32 node) const
	{
		auto item = std::ranges::upper_bound(m_items, node, {}, &Item::address);
		if (item == m_items.begin())
			return std::nullopt;
		--item;
		const u32 offset = node - item->address;
		if (offset >= LargestItem)
			return std::nullopt;
		return offset >= NativeDrawnItems::LabelNodeOffset && offset < LabelNodeEnd ? item->label : item->picture;
	}
} // namespace AVPE
