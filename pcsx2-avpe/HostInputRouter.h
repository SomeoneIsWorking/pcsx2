// AVPE product-host input routing. Fork-local; not for upstream PCSX2.
#pragma once

#include <unordered_set>

class QKeyEvent;

namespace AVPE
{
	class HostInputRouter final
	{
	public:
		bool HandleKeyPress(const QKeyEvent& event);
		bool HandleKeyRelease(const QKeyEvent& event);
		// The keyboard went to another window: no key is held any more.
		void LetGo();
		void Tick();

	private:
		// A letter of a new profile's name, while the screen for it is there.
		bool TypeName(const QKeyEvent& event);
		// In a mission what the key is bound to; else a letter triggers the prompted item it names this frame.
		bool HandleCommandKey(const QKeyEvent& event);
		// Orders, the camera, control groups and jumps; only when no navigation menu is active.
		bool HandleMissionKey(const QKeyEvent& event);

		std::unordered_set<int> m_consumed_keys;
		std::unordered_set<int> m_camera_keys;
	};
} // namespace AVPE
