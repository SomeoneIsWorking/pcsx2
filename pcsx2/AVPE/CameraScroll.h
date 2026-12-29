// Scrolls the mission's camera by the keys and at the picture's edges. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeInputCallbacks.h"

#include <array>
#include <atomic>
#include <functional>
#include <mutex>

namespace AVPE
{
	// The game's own way is a stick's: it gathers speed and runs out over most of a second, takes as long for the whole width near
	// as far away, and goes faster in a diagonal. This sets the camera's speed itself, in every frame before the camera's turn.
	class CameraScroll final
	{
	public:
		static constexpr u32 CameraInstance = Symbol::pThe__10GAvPCamera;
		// "Offset" in GAvPCamera's fields: from the place it looks at to the camera.
		static constexpr u32 OffsetOffset = 0x13C;
		// The unit it follows, which any move ends.
		static constexpr u32 FollowedOffset = 0x148;
		// Ground units a second: what the game speeds up to, and what it has. With both the same it changes nothing.
		static constexpr u32 WantedOffset = 0x158;
		static constexpr u32 SpeedOffset = 0x164;

		struct Guest
		{
			NativeInputCallbacks::Access read;
			std::function<bool(u32 address, u32 value)> write;

			static Guest Live();
		};

		enum class Source : u8
		{
			Keys,
			Edge,
		};

		// Any thread. To the right and down, from -1 to 1; holds until the next call. Both sources add up.
		void Go(Source source, float right, float down);
		bool Goes() const;
		// Any thread. Times the normal speed.
		void SetPace(const float pace) { m_pace.store(pace, std::memory_order_relaxed); }

		// EE thread, once a frame, before the camera's own turn.
		void Step(const Guest& guest, float seconds);

		void Reset();

		static CameraScroll& Process();

		// Of the camera's distance, a second.
		static constexpr float NormalSpeed = 1.2f;
		// In this time it has come two thirds of the way to a new speed.
		static constexpr float Response = 0.045f;

	private:
		struct Vector
		{
			float x = 0.0f;
			float y = 0.0f;
		};

		// Which way it is to go, no longer than 1.
		Vector Wanted() const;

		mutable std::mutex m_mutex;
		std::array<Vector, 2> m_sources{};
		std::atomic<float> m_pace{1.0f};
		// EE thread: on the screen, in camera distances a second.
		Vector m_speed;
		u32 m_camera = 0;
	};
} // namespace AVPE
