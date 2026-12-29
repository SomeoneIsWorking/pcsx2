// The setup screen's last picture, kept in the game's window until the game shows something. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <vector>

class GSTexture;

namespace AVPE
{
	// The front end draws it until the graphics are ready, and the graphics from their first picture on.
	class StartScene final
	{
	public:
		struct Picture
		{
			u32 width = 0;
			u32 height = 0;
			std::vector<u32> pixels; // red lowest
			bool IsEmpty() const { return pixels.empty(); }
		};

		// How long it takes to go. The first film begins in black.
		static inline constexpr std::chrono::milliseconds Fade{250};

		// The part of the picture, from 0 to 1, that fills a window of these sizes with nothing left bare and nothing stretched.
		struct Part
		{
			float left, top, right, bottom;
		};
		static Part Filling(u32 picture_width, u32 picture_height, float width, float height);

		// Before a start. One without pixels shows nothing.
		void Show(std::shared_ptr<const Picture> picture);
		// The game's thread: the game shows something now, in the picture after those that already wait to be shown.
		void End();
		// GS thread, into the current ImGui frame. Whether there was something to show.
		bool Render(float width, float height);
		// GS thread, before the device goes.
		void Release();
		// Any thread: the graphics have shown a picture since Show.
		bool IsPresented() const { return m_presented.load(std::memory_order_relaxed); }
		// Any thread: the window has the front end's drawing of it, and nothing of the graphics' yet.
		bool IsInWindow() const { return m_shown.load(std::memory_order_acquire) && !IsPresented(); }

		static StartScene& Process();

	private:
		using Clock = std::chrono::steady_clock;

		std::atomic_bool m_shown{false};
		std::atomic_bool m_presented{false};
		// Set while no thread of the game's runs, then the GS thread's.
		std::shared_ptr<const Picture> m_picture;
		GSTexture* m_texture = nullptr;
		std::optional<Clock::time_point> m_ended;
	};
} // namespace AVPE
