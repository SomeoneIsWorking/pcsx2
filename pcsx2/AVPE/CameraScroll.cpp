// Scrolls the mission's camera by the keys and at the picture's edges. Fork-local.

#include "AVPE/CameraScroll.h"

#include "AVPE/MissionIntro.h"

#include "vtlb.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <utility>

namespace AVPE
{
	CameraScroll::Guest CameraScroll::Guest::Live()
	{
		return {
			.read = {},
			.write = [](const u32 address, const u32 value) { return vtlb_memSafeWriteBytes(address, &value, sizeof(value)); },
		};
	}

	void CameraScroll::Go(const Source source, const float right, const float down)
	{
		std::lock_guard lock(m_mutex);
		m_sources[static_cast<size_t>(source)] = {right, down};
	}

	CameraScroll::Vector CameraScroll::Wanted() const
	{
		std::lock_guard lock(m_mutex);
		Vector sum;
		for (const Vector& source : m_sources)
		{
			sum.x += source.x;
			sum.y += source.y;
		}
		const float length = std::max(std::hypot(sum.x, sum.y), 1.0f);
		return {sum.x / length, sum.y / length};
	}

	bool CameraScroll::Goes() const
	{
		const Vector wanted = Wanted();
		return wanted.x != 0.0f || wanted.y != 0.0f;
	}

	void CameraScroll::Step(const Guest& guest, const float seconds)
	{
		const Vector wanted = Wanted();
		if (wanted.x == 0.0f && wanted.y == 0.0f && m_speed.x == 0.0f && m_speed.y == 0.0f)
			return;
		u32 camera = 0;
		std::array<float, 3> offset{};
		if (!guest.read.word(CameraInstance, &camera) || !guest.read.is_object(camera) || MissionIntro::Runs(guest.read.word))
		{
			m_speed = {};
			return;
		}
		if (std::exchange(m_camera, camera) != camera)
			m_speed = {};
		for (u32 axis = 0; axis < offset.size(); axis++)
		{
			u32 bits = 0;
			if (!guest.read.word(camera + OffsetOffset + axis * sizeof(u32), &bits))
				return;
			offset[axis] = std::bit_cast<float>(bits);
		}
		const float distance = std::hypot(offset[0], offset[1], offset[2]);
		const float ground = std::hypot(offset[0], offset[1]);
		if (!std::isfinite(distance) || ground <= 0.0f)
			return;

		const float pace = NormalSpeed * m_pace.load(std::memory_order_relaxed);
		const float part = 1.0f - std::exp(-std::max(seconds, 0.0f) / Response);
		m_speed.x += (wanted.x * pace - m_speed.x) * part;
		m_speed.y += (wanted.y * pace - m_speed.y) * part;
		if (std::hypot(wanted.x * pace - m_speed.x, wanted.y * pace - m_speed.y) < 0.02f)
			m_speed = {wanted.x * pace, wanted.y * pace};

		// The camera stands on the near side of what it looks at, which is down on the screen. With down to the south, east is right.
		const Vector down{offset[0] / ground, offset[1] / ground};
		const Vector right{down.y, -down.x};
		const std::array<float, 2> speed{(right.x * m_speed.x + down.x * m_speed.y) * distance, (right.y * m_speed.x + down.y * m_speed.y) * distance};
		guest.write(camera + FollowedOffset, 0);
		for (u32 axis = 0; axis < speed.size(); axis++)
		{
			guest.write(camera + WantedOffset + axis * sizeof(u32), std::bit_cast<u32>(speed[axis]));
			guest.write(camera + SpeedOffset + axis * sizeof(u32), std::bit_cast<u32>(speed[axis]));
		}
	}

	void CameraScroll::Reset()
	{
		std::lock_guard lock(m_mutex);
		m_sources = {};
	}

	CameraScroll& CameraScroll::Process()
	{
		static CameraScroll s_process_scroll;
		return s_process_scroll;
	}
} // namespace AVPE
