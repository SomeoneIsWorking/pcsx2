// Where moving objects are drawn between two turns of the game's rules. Fork-local.

#include "AVPE/DrawnPlaces.h"

#include "AVPE/GuestObjects.h"
#include "vtlb.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace AVPE
{
	namespace
	{
		constexpr size_t Coordinates = 3;

		DrawnPlaces s_process_drawn_places;

		// Rotations the short way round.
		float Turned(const float from, const float to, const float part)
		{
			return to - std::remainder(to - from, 2.0f * std::numbers::pi_v<float>) * (1.0f - part);
		}

		bool IsLeap(const DrawnPlaces::Place& from, const DrawnPlaces::Place& to)
		{
			return !(std::hypot(to[0] - from[0], to[1] - from[1], to[2] - from[2]) < DrawnPlaces::Leap);
		}
	} // namespace

	DrawnPlaces::Guest DrawnPlaces::Guest::Live()
	{
		return {
			.read = GuestObjects::ReadBytes,
			.write = [](const u32 address, const void* const source, const u32 size) { return vtlb_memSafeWriteBytes(address, source, size); },
			.object = [](const u32 handle) {
				u32 object = 0;
				return GuestObjects::ResolveHandle(handle, &object) ? object : 0; },
		};
	}

	bool DrawnPlaces::PutBack(const Guest& guest, const u32 object, Way* const way)
	{
		Place place{};
		if (guest.object(way->handle) != object || !guest.read(object + PlaceOffset, place.data(), sizeof(place)))
			return false;
		// Another place than the drawn one is newer than what is known here.
		const bool moved = place != way->drawn;
		if (way->is_drawn && !moved)
			guest.write(object + PlaceOffset, way->to.data(), sizeof(way->to));
		return !(way->is_drawn && moved);
	}

	void DrawnPlaces::Forget(const Guest& guest)
	{
		for (auto& [object, way] : m_ways)
			PutBack(guest, object, &way);
		m_ways.clear();
	}

	void DrawnPlaces::BeginTurn(const Guest& guest)
	{
		Forget(guest);
		m_new = std::exchange(m_newer, {});
	}

	void DrawnPlaces::Made(const u32 object)
	{
		m_ways.erase(object);
		m_newer.insert(object);
	}

	void DrawnPlaces::Move(const Guest& guest, const u32 object)
	{
		Way way;
		if (m_ways.contains(object) || m_new.contains(object) || m_newer.contains(object) ||
			!guest.read(object + HandleOffset, &way.handle, sizeof(way.handle)) || way.handle == 0 ||
			!guest.read(object + PlaceOffset, way.from.data(), sizeof(way.from)))
		{
			return;
		}
		m_ways.emplace(object, way);
	}

	void DrawnPlaces::Draw(const Guest& guest, const float part)
	{
		std::erase_if(m_ways, [&](auto& entry) {
			auto& [object, way] = entry;
			if (!PutBack(guest, object, &way) || !guest.read(object + PlaceOffset, way.to.data(), sizeof(way.to)))
				return true;
			way.is_drawn = false;
			if (way.from == way.to || IsLeap(way.from, way.to))
				return true;
			for (size_t axis = 0; axis < Coordinates; axis++)
			{
				way.drawn[axis] = std::lerp(way.from[axis], way.to[axis], part);
				way.drawn[Coordinates + axis] = Turned(way.from[Coordinates + axis], way.to[Coordinates + axis], part);
			}
			way.is_drawn = guest.write(object + PlaceOffset, way.drawn.data(), sizeof(way.drawn));
			return false;
		});
	}

	DrawnPlaces& DrawnPlaces::Process()
	{
		return s_process_drawn_places;
	}
} // namespace AVPE
