// A button for the Dropship Uplink on AVP:E's mission HUD. Fork-local.

#include "AVPE/NativeUplinkButton.h"

#include "AVPE/GuestObjects.h"
#include "AVPE/NativeStatPanel.h"
#include "AVPE/NativeUnitCommands.h"

#include <algorithm>

namespace AVPE::NativeUplinkButton
{
	namespace
	{
		constexpr u32 FirstChildOffset = 0x08;
		constexpr u32 NextSiblingOffset = 0x10;
		constexpr u32 MaxItems = 64;
		// In framebuffer pixels.
		constexpr float Height = 20.0f;
		constexpr float Width = 84.0f;
		// From the credits' number, whose picture spans the whole corner of the HUD, to the
		// middle of its box and to just above it.
		constexpr float NumberToMiddle = 24.0f;
		constexpr float NumberToButton = 32.0f;
	} // namespace

	void Add(const std::span<const NativeDrawnItems::Part> parts, const GuestReader read, PromptFrame* const frame)
	{
		const auto word = [read](const u32 address, u32* const value) {
			return GuestObjects::IsPlausibleAddress(address) && read(address, value, sizeof(*value));
		};
		u32 hud = 0;
		u32 card = 0;
		u32 vtable = 0;
		u32 unit = 0;
		u32 count = 0;
		u32 item = 0;
		if (parts.empty() || !word(NativeUnitCommands::InGameMenuPointer, &hud) ||
			!word(hud + NativeUnitCommands::CurrentMenuOffset, &card) || !word(card, &vtable) ||
			vtable != NativeUnitCommands::CardVtable || !NativeStatPanel::ReadSelection(word, &unit, &count) ||
			count != 1 || !word(unit, &vtable) || vtable != Symbol::__vt__15GMarineCommTech ||
			!word(card + FirstChildOffset, &item))
		{
			return;
		}
		for (u32 index = 0; item != 0 && index < MaxItems; index++)
		{
			if (!word(item, &vtable))
				return;
			if (vtable == Symbol::__vt__16GInterfaceButton)
			{
				const auto credits =
					std::ranges::find(parts, item + NativeDrawnItems::LabelNodeOffset, &NativeDrawnItems::Part::node);
				if (credits == parts.end())
					return;
				const float centre = credits->rect.left + NumberToMiddle;
				const float bottom = credits->rect.top - NumberToButton;
				frame->prompts.push_back({
					.key = {PromptKey::Kind::Special, 0},
					.item = item,
					.left = centre - Width * 0.5f,
					.top = bottom - Height,
					.right = centre + Width * 0.5f,
					.bottom = bottom,
				});
				return;
			}
			if (!word(item + NextSiblingOffset, &item))
				return;
		}
	}
} // namespace AVPE::NativeUplinkButton
