// Keeps the mouse on the game's screen: with a second screen beside it the cursor would run past the edge that scrolls.
#pragma once

#include <memory>

class QWindow;

namespace AVPE
{
	class MouseHold
	{
	public:
#ifdef __APPLE__
		// The cursor comes back after it has left, so its leaving means nothing while it is held.
		static constexpr bool PutsBack = true;
#else
		static constexpr bool PutsBack = false;
#endif

		MouseHold();
		~MouseHold();

		// Again with each tick, as systems let go by themselves. `surface` lies in `window` and fills it.
		void Keep(QWindow& window, QWindow& surface);
		void LetGo();
		bool IsHeld() const { return m_held; }

	private:
		// What this system's way needs.
		struct System;

		std::unique_ptr<System> m_system;
		bool m_held = false;
	};
} // namespace AVPE
