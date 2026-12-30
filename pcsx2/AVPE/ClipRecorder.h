// The last seconds of the game, with picture and sound, for the report of a problem (plan 0048). Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <lucent/clip.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <span>

namespace AVPE
{
	// Kept in memory only. Off until something starts it, and then neither a picture nor a sound is touched.
	class ClipRecorder final
	{
	public:
		static constexpr int Rate = 12; // pictures a second
		static constexpr u32 Height = 288;

		ClipRecorder();
		~ClipRecorder();

		// Any thread. False where the window's picture cannot be read (FinishedPicture::Allow).
		bool Start();
		// What was kept is gone.
		void Stop();
		// Between these the game stands still, and what is kept stays as it is; the time does not count. Nothing while it is off.
		void Hold();
		void GoOn();
		bool IsOn() const { return m_on.load(std::memory_order_relaxed); }
		// Copies all of it; nothing in it while off.
		lucent::clip::Clip Kept() const;

		// Seconds of the clock that the pictures and the sound share.
		static double Now();

		// GS thread. Asked before a picture is made; `shown_at` is when it was shown, for it comes some pictures later.
		bool IsPictureDue(double now) const;
		void GivePicture(const u8* rows, u32 pitch, u32 width, u32 height, double shown_at);

		// The thread of the sound chip: what it has just made, both sides in turn, before the player's volume.
		void GiveSound(std::span<const float> samples, double now);

		static ClipRecorder& Process();

	private:
		struct Recording;
		std::shared_ptr<Recording> Current() const;

		std::atomic_bool m_on{false};
		mutable std::mutex m_mutex;
		std::shared_ptr<Recording> m_recording;
	};
} // namespace AVPE
