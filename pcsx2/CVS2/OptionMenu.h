// The options without their MEMORY CARD entry. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

namespace CVS2
{
	// The cursor passes the entry by, it is not drawn, and those below it stand a row higher.
	// The game's thread, all of it.
	class OptionMenu final
	{
	public:
		// Whether the game's instruction at `pc` is one of those that call Step.
		static bool IsStep(u32 pc);
		void Step(u32 pc);

		static OptionMenu& Process();

	private:
		void PlaceDiamond() const;
		void PassEntry();
		void PlaceLabel(u32 work) const;

		// Where the cursor was a frame ago.
		u32 m_cursor = 0;
	};
} // namespace CVS2
