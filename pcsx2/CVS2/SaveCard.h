// The memory card file the game saves on. Fork-local.

#pragma once

namespace CVS2::SaveCard
{
	// The only card, in EmuFolders::MemoryCards.
	inline constexpr const char* FileName = "Mcd001.ps2";

	// Before the console starts: makes a formatted card unless there is one. False, with the reason logged, if there is none after it.
	bool Prepare();
	// The game cannot read its save: a copy stays beside the card, since the game is going to save over it.
	void KeepUnreadable();
} // namespace CVS2::SaveCard
