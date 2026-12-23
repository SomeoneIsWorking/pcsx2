// Which button the screen after a mission starts on. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeProfileName.h"

namespace AVPE::NativeMissionEnd
{
	inline constexpr u32 MenuVtable = Symbol::__vt__15GMissionEndMenu;
	// In GMenu::Input, menu in s1: nothing has the focus yet, and the menu's first choice is read next.
	inline constexpr u32 FirstFocusPc = Symbol::Input__5GMenuF12InputActions + 0xD0;
	inline constexpr u32 FirstChoiceOffset = 0x268;
	inline constexpr u32 NextLevelOffset = 0x2C0;
	inline constexpr u32 ReplayOffset = 0x2C4;
	inline constexpr u32 ItemFlagsOffset = 0x10C;
	inline constexpr u32 SelectableFlag = 0x10;

	// The game names no first choice here, so Enter would load a game. It goes on instead, or tries again.
	inline void ChooseFirst(const NativeProfileName::Guest& guest, const u32 menu)
	{
		const auto word = [&guest](const u32 address) {
			u32 value = 0;
			return guest.read.word(address, &value) ? value : 0;
		};
		if (!guest.read.is_object(menu) || word(menu) != MenuVtable || word(menu + FirstChoiceOffset) != 0)
			return;
		for (const u32 offset : {NextLevelOffset, ReplayOffset})
		{
			const u32 item = word(menu + offset);
			if (guest.read.is_object(item) && (word(item + ItemFlagsOffset) & SelectableFlag) != 0)
			{
				guest.write(menu + FirstChoiceOffset, item);
				return;
			}
		}
	}
} // namespace AVPE::NativeMissionEnd
