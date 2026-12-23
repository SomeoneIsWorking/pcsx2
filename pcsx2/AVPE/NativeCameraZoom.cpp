// The mouse wheel's zoom in a mission, which the PS2 game has none of. Fork-local.

#include "AVPE/NativeCameraZoom.h"

#include "AVPE/MissionIntro.h"

#include "vtlb.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <utility>

namespace AVPE
{
	namespace
	{
		NativeCameraZoom s_process_camera_zoom;
	}

	NativeCameraZoom::Guest NativeCameraZoom::Guest::Live()
	{
		return {
			.read = {},
			.write = [](const u32 address, const u32 value) { return vtlb_memSafeWriteBytes(address, &value, sizeof(value)); },
		};
	}

	void NativeCameraZoom::Wheel(const float steps)
	{
		std::lock_guard lock(m_mutex);
		m_steps += steps;
	}

	void NativeCameraZoom::Step(const Guest& guest)
	{
		std::lock_guard lock(m_mutex);
		const float steps = std::exchange(m_steps, 0.0f);
		if (steps == 0.0f && !m_target.has_value())
			return;
		u32 camera = 0;
		std::array<float, 3> offset{};
		if (!guest.read.word(CameraInstance, &camera) || !guest.read.is_object(camera) || camera != std::exchange(m_camera, camera))
			m_target.reset();
		if (!guest.read.is_object(camera) || MissionIntro::Runs(guest.read.word))
			return;
		for (u32 axis = 0; axis < offset.size(); axis++)
		{
			u32 bits = 0;
			if (!guest.read.word(camera + OffsetOffset + axis * sizeof(u32), &bits))
				return;
			offset[axis] = std::bit_cast<float>(bits);
		}
		const float distance = std::hypot(offset[0], offset[1], offset[2]);
		if (!std::isfinite(distance) || distance <= 0.0f)
			return;
		if (steps != 0.0f)
			m_target = std::clamp(m_target.value_or(distance) * std::pow(PerStep, steps), Nearest, Farthest);
		if (!m_target.has_value())
			return;
		float next = std::lerp(distance, *m_target, Approach);
		if (std::abs(*m_target - next) < 0.02f)
		{
			next = *m_target;
			m_target.reset();
		}
		for (u32 axis = 0; axis < offset.size(); axis++)
			guest.write(camera + OffsetOffset + axis * sizeof(u32), std::bit_cast<u32>(offset[axis] * next / distance));
	}

	NativeCameraZoom& NativeCameraZoom::Process()
	{
		return s_process_camera_zoom;
	}
} // namespace AVPE
