// The game loads and saves without asking or telling the player about memory cards. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

namespace CVS2
{
	// It answers the questions of the game's own card flow and leaves out its texts; the reading and writing stay the game's.
	// The game's thread, all of it. After the reference port's host_save.c (MIT, cvs2-decomp).
	class SilentSaves final
	{
	public:
		// Whether the game's instruction at `pc` is one of those that call Step.
		static bool IsStep(u32 pc);
		// All are first instructions of functions; it may return from the function at once.
		void Step(u32 pc);

		static SilentSaves& Process();

	private:
		void LoadAtStart();
		void AnswerAtStart();
		void SaveByItself();
		void EndFailedSave();
		void MoveCardScreen();
		void FailCardScreen();
		void SetFade();
		void ShowReplayText();

		// The replay screen's message of the last frame.
		u32 m_replay_text = 0;
	};
} // namespace CVS2
