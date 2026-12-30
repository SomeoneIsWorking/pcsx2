// Shots on their way out of a wide picture. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <array>
#include <vector>

namespace CVS2
{
	// The game takes a shot away once it is outside its 640 columns, which a wide picture shows. The fight has to go on without it, as the
	// next one may be thrown from then on. So its last drawing flies on by itself, given to the game only while it draws.
	// The game's thread, all of it.
	class PassingShots final
	{
	public:
		// The game found that the shot has left its picture, and takes it away.
		void Leave(u32 work);
		// The game is about to draw its fighters and shots, and has drawn them. `reach` is the farthest column shown from the middle.
		void Join(float reach);
		void Part();
		void Forget();

	private:
		using Work = std::array<u8, 0x140>;
		struct Drawn
		{
			u32 work;
			s16 x;
			s16 y;
			// Since its drawing before: the game checks a shot before it moves it, so its place when it leaves says nothing of its way.
			int step_x = 0;
			int step_y = 0;
		};
		struct Leaver
		{
			u32 work;
			Work kept;
		};
		struct Shot
		{
			Work kept;
			int x;
			int y;
			int step_x;
			int step_y;
		};
		struct Borrowed
		{
			u32 work;
			Work kept;
			u32 count_at;
			u8 count;
		};

		static std::vector<Drawn>::const_iterator Find(const std::vector<Drawn>& drawn, u32 work);
		void LetFly(const std::vector<Drawn>& now);

		std::vector<Drawn> m_drawn;
		std::vector<Leaver> m_leavers;
		std::vector<Shot> m_shots;
		std::vector<Borrowed> m_borrowed;
	};
} // namespace CVS2
