// Runs the game's loads at the PC's speed. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <atomic>
#include <optional>

namespace AVPE
{
	// The game's loads are mostly work for its processor, which is held to the PS2's speed.
	// While it runs neither a frame of its own nor a film there is nothing to keep time for.
	class LoadPace final
	{
	public:
		// Fields of the TV's 60 a second without either. A frame is two, a slow one a few more.
		static inline constexpr u32 QuietFields = 10;

		// The player's program only: the control tests measure loads at the guest's own speed.
		void Enable() { m_enabled.store(true, std::memory_order_relaxed); }

		// EE thread: the game ran a frame, or decoded a film's picture.
		void Beat();
		// CPU thread: what comes now is work, not play, so do not wait to find out.
		void Hurry() { m_quiet = QuietFields; }
		// CPU thread, once a field: whether to run without a limit, when that changes.
		std::optional<bool> Field();

		// From power-on to the first film or menu the game itself shows nothing.
		bool IsStarting() const { return m_enabled.load(std::memory_order_relaxed) && !m_started.load(std::memory_order_relaxed); }
		// GS thread, into the current ImGui frame.
		void RenderSign(float width, float height) const;

		static LoadPace& Process();

	private:
		std::atomic_bool m_enabled{false};
		std::atomic_bool m_started{false};
		u32 m_quiet = QuietFields;
		bool m_fast = false;
	};
} // namespace AVPE
