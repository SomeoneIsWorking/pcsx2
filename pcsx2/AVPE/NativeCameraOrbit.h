// The mouse's zoom and turn of the mission camera, which the PS2 game has only as a cheat. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeInputCallbacks.h"

#include <functional>
#include <mutex>
#include <optional>

namespace AVPE
{
	// The game keeps the way from the place the camera looks at to the camera as a vector, which only
	// its Gyrate changes, for a camera cheat. Scrolling follows the heading by itself.
	class NativeCameraOrbit final
	{
	public:
		static constexpr u32 CameraInstance = Symbol::pThe__10GAvPCamera;
		// Three floats, z up: "Offset" in GAvPCamera's fields.
		static constexpr u32 OffsetOffset = 0x13C;
		// Every mission's camera starts from one record on the disc, (0, 21.395, 26.743). The camera's own copy of what it
		// started with is of no use: after a load that is what was saved.
		static constexpr float StraightHeading = 1.5708f;
		static constexpr float StraightTilt = 0.8961f;
		// The upper limits and the lowest tilt are Gyrate's own; a mission starts at 34.
		static constexpr float Nearest = 14.0f;
		static constexpr float Farthest = 45.0f;
		static constexpr float Lowest = 0.5f;
		static constexpr float Highest = 1.1f;
		static constexpr float PerStep = 0.88f;

		struct Guest
		{
			NativeInputCallbacks::Access read;
			std::function<bool(u32 address, u32 value)> write;

			static Guest Live();
		};

		// Positive steps go nearer.
		void Wheel(float steps);
		// In radians; positive turns the camera to its left, and lifts it.
		void Turn(float left, float up);
		// Back to the heading and tilt a mission starts with; the distance stays.
		void Straighten();
		// EE thread, once a frame.
		void Step(const Guest& guest);

		static NativeCameraOrbit& Process();

	private:
		// Of the way left, in one frame.
		static constexpr float Approach = 0.3f;

		struct Orbit
		{
			float heading = 0.0f;
			float tilt = 0.0f;
			float distance = 0.0f;
		};

		struct Input
		{
			float steps = 0.0f;
			float left = 0.0f;
			float up = 0.0f;
			bool straighten = false;

			bool operator==(const Input&) const = default;
		};

		static std::optional<Orbit> ReadOrbit(const Guest& guest, u32 address);

		std::mutex m_mutex;
		Input m_input;
		u32 m_camera = 0;
		Orbit m_now;
		// Where the camera is on its way to.
		std::optional<Orbit> m_target;
	};
} // namespace AVPE
