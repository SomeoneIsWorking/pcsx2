// The mouse's zoom and turn of the mission camera, which the PS2 game has only as a cheat. Fork-local.

#include "AVPE/NativeCameraOrbit.h"

#include "AVPE/MissionIntro.h"

#include "vtlb.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <numbers>
#include <utility>

namespace AVPE
{
	namespace
	{
		NativeCameraOrbit s_process_camera_orbit;
	}

	NativeCameraOrbit::Guest NativeCameraOrbit::Guest::Live()
	{
		return {
			.read = {},
			.write = [](const u32 address, const u32 value) { return vtlb_memSafeWriteBytes(address, &value, sizeof(value)); },
		};
	}

	void NativeCameraOrbit::Wheel(const float steps)
	{
		std::lock_guard lock(m_mutex);
		m_input.steps += steps;
	}

	void NativeCameraOrbit::Turn(const float left, const float up)
	{
		std::lock_guard lock(m_mutex);
		m_input.left += left;
		m_input.up += up;
	}

	void NativeCameraOrbit::Straighten()
	{
		std::lock_guard lock(m_mutex);
		m_input = {.steps = m_input.steps, .straighten = true};
	}

	std::optional<NativeCameraOrbit::Orbit> NativeCameraOrbit::ReadOrbit(const Guest& guest, const u32 address)
	{
		std::array<float, 3> offset{};
		for (u32 axis = 0; axis < offset.size(); axis++)
		{
			u32 bits = 0;
			if (!guest.read.word(address + axis * sizeof(u32), &bits))
				return std::nullopt;
			offset[axis] = std::bit_cast<float>(bits);
		}
		const float distance = std::hypot(offset[0], offset[1], offset[2]);
		if (!std::isfinite(distance) || distance <= 0.0f)
			return std::nullopt;
		return Orbit{std::atan2(offset[1], offset[0]), std::asin(offset[2] / distance), distance};
	}

	void NativeCameraOrbit::Step(const Guest& guest)
	{
		std::lock_guard lock(m_mutex);
		const Input input = std::exchange(m_input, {});
		if (input == Input{} && !m_target.has_value())
			return;
		u32 camera = 0;
		if (!guest.read.word(CameraInstance, &camera) || !guest.read.is_object(camera) || camera != std::exchange(m_camera, camera))
			m_target.reset();
		if (!guest.read.is_object(camera) || MissionIntro::Runs(guest.read.word))
			return;
		if (!m_target.has_value())
		{
			const std::optional<Orbit> now = ReadOrbit(guest, camera + OffsetOffset);
			if (!now.has_value())
				return;
			m_now = *now;
			m_target = now;
		}
		if (input.steps != 0.0f)
			m_target->distance = std::clamp(m_target->distance * std::pow(PerStep, input.steps), Nearest, Farthest);
		if (input.straighten)
		{
			// The short way round.
			m_target->heading = m_now.heading + std::remainder(StraightHeading - m_now.heading, 2.0f * std::numbers::pi_v<float>);
			m_target->tilt = StraightTilt;
		}
		m_target->heading += input.left;
		if (input.up != 0.0f)
			m_target->tilt = std::clamp(m_target->tilt + input.up, Lowest, Highest);

		m_now.heading = std::lerp(m_now.heading, m_target->heading, Approach);
		m_now.tilt = std::lerp(m_now.tilt, m_target->tilt, Approach);
		m_now.distance = std::lerp(m_now.distance, m_target->distance, Approach);
		if (std::abs(m_target->distance - m_now.distance) < 0.02f && std::abs(m_target->heading - m_now.heading) < 0.001f &&
			std::abs(m_target->tilt - m_now.tilt) < 0.001f)
		{
			m_now = *m_target;
			m_target.reset();
		}
		const float ground = m_now.distance * std::cos(m_now.tilt);
		const std::array offset{ground * std::cos(m_now.heading), ground * std::sin(m_now.heading), m_now.distance * std::sin(m_now.tilt)};
		for (u32 axis = 0; axis < offset.size(); axis++)
			guest.write(camera + OffsetOffset + axis * sizeof(u32), std::bit_cast<u32>(offset[axis]));
	}

	NativeCameraOrbit& NativeCameraOrbit::Process()
	{
		return s_process_camera_orbit;
	}
} // namespace AVPE
