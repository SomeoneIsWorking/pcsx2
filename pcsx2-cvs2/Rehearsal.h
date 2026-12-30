// A fight played by a written list of buttons, each at its frame, for the port's own checks: the same list gives the same fight.
#pragma once

#include "pcsx2-cvs2/PadHold.h"

#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace CVS2
{
	// The game's thread.
	class Rehearsal final
	{
	public:
		// The list has one entry per line, "@FRAME" counted from the saved state:
		//   press @30 0 cross 4      player 0 holds a button for 4 frames
		//   write @0 3f2564 04 300   puts bytes into the console's memory, for 300 frames
		//   watch 49cfa0 64          keeps this memory of every frame in the record
		//   until 600
		// Empty when it was understood.
		std::string Read(std::string_view list);
		// The record: the watched bytes of each frame, one after the other. Empty name for none.
		bool Record(const std::string& file);
		void Step(PadHold& pads);
		bool IsRunning() const { return m_frame < m_end; }

	private:
		struct Press
		{
			u32 frame;
			u32 player;
			u32 button;
			u32 frames;
		};
		struct Write
		{
			u32 frame;
			u32 address;
			std::string bytes;
			u32 frames;
		};
		struct Watch
		{
			u32 address;
			u32 size;
		};

		std::vector<Press> m_presses;
		std::vector<Write> m_writes;
		std::vector<Watch> m_watched;
		std::ofstream m_record;
		u32 m_frame = 0;
		u32 m_end = 0;
	};
} // namespace CVS2
