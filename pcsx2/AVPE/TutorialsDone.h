// Which tutorials a player has finished, kept in the profile and marked in the menu. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeDrawnItems.h"
#include "AVPE/NativeProfileName.h"
#include "AVPE/PresentedDisplay.h"
#include "AVPE/Veil.h"

#include <span>
#include <vector>

namespace AVPE::TutorialsDone
{
	// The game itself notes nothing: the five tutorials share one bit of the profile, which is set from the start. Above the bits of its
	// missions, a word of its profile has five free, which the game writes and reads with the rest.
	inline constexpr u32 ProfileInstance = Symbol::pThe__14CPlayerProfile;
	inline constexpr u32 CompletedOffset = 0x08;
	inline constexpr u32 FirstBit = 27;
	inline constexpr u32 Count = 5;

	// The file of the level that was played.
	inline constexpr u32 LevelName = Symbol::AvPGameStats + 0x74;

	// The screen after a mission keeps the profile; before that.
	inline constexpr u32 EndPc = Symbol::Process__23GEndGameSaveProfileMenuFv;
	void NoteEnd(const NativeProfileName::Guest& guest);

	struct Mark
	{
		// Of the item it belongs to, in a picture of 1 by 1.
		DisplayRect item;
		u32 layer = 0;
		Veil veil = {};
	};
	// What a frame shows of the finished ones: the items that start them.
	std::vector<Mark> Find(const NativeInputCallbacks::Access& read, std::span<const NativeDrawnItems::Part> drawn, float width, float height);

	// GS thread.
	void Draw(std::span<const Mark> marks, const DisplayRect& display);
} // namespace AVPE::TutorialsDone
