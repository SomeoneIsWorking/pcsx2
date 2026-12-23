// The mouse wheel's zoom in a mission, which the PS2 game has none of. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeInputCallbacks.h"

#include <functional>
#include <mutex>
#include <optional>

namespace AVPE
{
	class NativeCameraZoom final
	{
	public:
		static constexpr u32 CameraInstance = Symbol::pThe__10GAvPCamera;
		// From the place it looks at to the camera, three floats: "Offset" in GAvPCamera's fields.
		static constexpr u32 OffsetOffset = 0x13C;
		// The upper limit is the one the game's own unused Gyrate keeps; a mission starts at 34.
		static constexpr float Nearest = 14.0f;
		static constexpr float Farthest = 45.0f;
		static constexpr float PerStep = 0.88f;

		struct Guest
		{
			NativeInputCallbacks::Access read;
			std::function<bool(u32 address, u32 value)> write;

			static Guest Live();
		};

		// Positive steps go nearer.
		void Wheel(float steps);
		// EE thread, once a frame.
		void Step(const Guest& guest);

		static NativeCameraZoom& Process();

	private:
		// Of the way left, in one frame.
		static constexpr float Approach = 0.3f;

		std::mutex m_mutex;
		float m_steps = 0.0f;
		u32 m_camera = 0;
		// The distance the camera is on its way to.
		std::optional<float> m_target;
	};
} // namespace AVPE
