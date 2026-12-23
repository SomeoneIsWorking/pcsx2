// PC keys for the stances AVP:E's order card shows around a picture of the d-pad. Fork-local.

#include "AVPE/NativeStanceKeys.h"

#include "AVPE/GuestObjects.h"
#include "AVPE/NativeMenuItems.h"
#include "AVPE/NativePromptPlacement.h"
#include "AVPE/NativeUnitCommands.h"

#include <algorithm>
#include <array>
#include <optional>

namespace AVPE::NativeStanceKeys
{
	namespace
	{
		constexpr u32 FirstChildOffset = 0x08;
		constexpr u32 NextSiblingOffset = 0x10;
		constexpr u32 MaxItems = 64;
		// A GMenuItem that is the choice in force, such as the current stance.
		constexpr u32 ChosenFlag = 0x40;
		// Between the caps and the labels around them.
		constexpr float Gap = 2.0f;

		struct Side
		{
			float x;
			float y;
		};
		// By NativeUnitCommands::GroupHotkeys: d-pad up, right, down, left.
		constexpr std::array<Side, 4> Sides{{{0.0f, -1.0f}, {1.0f, 0.0f}, {0.0f, 1.0f}, {-1.0f, 0.0f}}};

		bool ReadWord(const GuestReader read, const u32 address, u32* const value)
		{
			return GuestObjects::IsPlausibleAddress(address) && read(address, value, sizeof(*value));
		}

		const NativeDrawnItems::Rect* LabelOf(const std::span<const NativeDrawnItems::Part> parts, const u32 item)
		{
			const auto part = std::ranges::find(parts, item + NativeDrawnItems::LabelNodeOffset, &NativeDrawnItems::Part::node);
			return part == parts.end() ? nullptr : &part->rect;
		}
	} // namespace

	void Add(const std::span<const NativeDrawnItems::Part> parts, const GuestReader read, NativePromptKeys* const keys,
		PromptFrame* const frame)
	{
		u32 hud = 0;
		u32 card = 0;
		u32 vtable = 0;
		u32 item = 0;
		if (parts.empty() || !ReadWord(read, NativeUnitCommands::InGameMenuPointer, &hud) ||
			!ReadWord(read, hud + NativeUnitCommands::CurrentMenuOffset, &card) || !ReadWord(read, card, &vtable) ||
			vtable != NativeUnitCommands::CardVtable || !ReadWord(read, card + FirstChildOffset, &item))
		{
			return;
		}

		std::array<u32, Sides.size()> stances{};
		for (u32 index = 0; item != 0 && index < MaxItems; index++)
		{
			u32 hotkey = 0;
			u32 next = 0;
			if (!ReadWord(read, item, &vtable) || !ReadWord(read, item + NativeMenuItems::ItemHotkeyOffset, &hotkey) ||
				!ReadWord(read, item + NextSiblingOffset, &next))
			{
				return;
			}
			if (vtable == Symbol::__vt__18GCommandListButton)
			{
				const auto side = std::ranges::find(NativeUnitCommands::GroupHotkeys, hotkey);
				if (side != NativeUnitCommands::GroupHotkeys.end())
					stances[static_cast<size_t>(side - NativeUnitCommands::GroupHotkeys.begin())] = item;
			}
			item = next;
		}
		// The d-pad is part of the panel's one picture, so the labels around it tell where it is.
		std::array<const NativeDrawnItems::Rect*, Sides.size()> labels{};
		for (size_t index = 0; index < stances.size(); index++)
		{
			labels[index] = stances[index] == 0 ? nullptr : LabelOf(parts, stances[index]);
			if (labels[index] == nullptr)
				return;
		}
		const CoverRect pad{labels[3]->right + Gap, labels[0]->bottom + Gap, labels[1]->left - Gap, labels[2]->top - Gap};
		const float third = std::min(pad.right - pad.left, pad.bottom - pad.top) / 3.0f;
		// The overlay draws each rectangle this much larger.
		const float half = third * 0.5f - NativePromptOverlay::CoverMargin;
		if (half <= 0.0f)
			return;
		const float centre_x = (pad.left + pad.right) * 0.5f;
		const float centre_y = (pad.top + pad.bottom) * 0.5f;
		const float reach = third * 1.5f - NativePromptOverlay::CoverMargin;
		frame->covers.push_back({centre_x - reach, centre_y - reach, centre_x + reach, centre_y + reach});
		for (size_t index = 0; index < stances.size(); index++)
		{
			u32 text = 0;
			u32 flags = 0;
			if (!ReadWord(read, stances[index] + NativePromptPlacement::ItemTextOffset, &text) ||
				!ReadWord(read, stances[index] + NativeMenuItems::ItemFlagsOffset, &flags))
			{
				continue;
			}
			const float x = centre_x + Sides[index].x * third;
			const float y = centre_y + Sides[index].y * third;
			frame->prompts.push_back({
				.key = {PromptKey::Kind::Command, keys->NextLetter(NativePromptPlacement::ReadLabel(text, read))},
				.item = stances[index],
				.left = x - half,
				.top = y - half,
				.right = x + half,
				.bottom = y + half,
				.active = (flags & ChosenFlag) != 0,
			});
		}
	}
} // namespace AVPE::NativeStanceKeys
