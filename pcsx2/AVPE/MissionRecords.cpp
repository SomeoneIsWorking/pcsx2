// What the console's own menus note down about the player's orders. Fork-local.

#include "AVPE/MissionRecords.h"

#include "AVPE/MissionHudModel.h"

#include <bit>
#include <utility>

namespace AVPE
{
	namespace
	{
		MissionRecords s_process_records;

		u32 ReadObject(const MissionRecords::Guest& guest, const u32 instance)
		{
			u32 object = 0;
			return guest.read.word(instance, &object) && guest.read.is_object(object) ? object : 0;
		}

		void WritePlace(const MissionRecords::Guest& guest, const u32 address, const MissionRecords::Place& place)
		{
			for (u32 axis = 0; axis < place.size(); axis++)
				guest.write(address + axis * sizeof(u32), std::bit_cast<u32>(place[axis]));
		}

		// Writes the guest's clock there and tells the HUD, 0 when there is none.
		u32 Stamp(const MissionRecords::Guest& guest, const u32 offset)
		{
			const u32 hud = ReadObject(guest, MissionHudModel::HudInstance);
			u32 now = 0;
			if (hud == 0 || !guest.read.word(Symbol::tGameTime__10CGameTimer, &now))
				return 0;
			guest.write(hud + offset, now);
			return hud;
		}
	} // namespace

	void MissionRecords::BattleAsked(const Guest& guest, const u32 minimap)
	{
		Stamp(guest, BattleTimeOffset);
		u32 newest = 0;
		u32 now = 0;
		u32 ends = 0;
		if (!guest.read.is_object(minimap) || !guest.read.word(minimap + BattleNewestOffset, &newest) || !guest.read.word(Symbol::tGameTime__10CGameTimer, &now))
			return;
		const u32 place = minimap + BattleEndsOffset + newest % Battles * BattleSize;
		if (guest.read.word(place, &ends) && ends != 0 && std::bit_cast<float>(ends) <= std::bit_cast<float>(now))
			guest.write(place, std::bit_cast<u32>(std::bit_cast<float>(now) + 0.1f));
	}

	void MissionRecords::CameraJumped(const Guest& guest, const Place& place)
	{
		if (const u32 camera = ReadObject(guest, Symbol::pThe__10GAvPCamera); camera != 0)
			WritePlace(guest, camera + CameraJumpOffset, place);
	}

	void MissionRecords::RouteSent(const Guest& guest, const u32 places)
	{
		if (const u32 hud = Stamp(guest, RouteTimeOffset); hud != 0)
			guest.write(hud + RouteCountOffset, places);
	}

	void MissionRecords::GatherSent(const Guest& guest, const Place& from, const std::optional<Place>& to)
	{
		const u32 hud = Stamp(guest, GatherTimeOffset);
		if (hud == 0)
			return;
		WritePlace(guest, hud + GatherFromOffset, from);
		if (to.has_value())
			WritePlace(guest, hud + GatherToOffset, *to);
	}

	void MissionRecords::ShopOpened(const Guest& guest)
	{
		Stamp(guest, ShopTimeOffset);
	}

	void MissionRecords::ExpectAdded()
	{
		std::lock_guard lock(m_mutex);
		m_expected = Patience;
	}

	void MissionRecords::Step(const Guest& guest, const bool orders_seen)
	{
		std::lock_guard lock(m_mutex);
		const u32 hud = ReadObject(guest, MissionHudModel::HudInstance);
		const u32 pointer = ReadObject(guest, MissionHudModel::PointerInstance);
		u32 list = 0;
		u32 selected = 0;
		if (hud == 0 || pointer == 0 || !guest.read.word(pointer + SelectionOffset, &list) || !guest.read.is_address(list) ||
			!guest.read.word(list + sizeof(u32), &selected))
		{
			m_expected = 0;
			m_selected = 0;
			m_orders_seen = false;
			return;
		}
		if (m_expected != 0 && selected != m_selected)
		{
			Stamp(guest, AddedTimeOffset);
			guest.write(hud + AddedCountOffset, selected - m_selected);
			guest.write(hud + AddedToOffset, m_selected);
			m_expected = 0;
		}
		else if (m_expected != 0)
		{
			m_expected--;
		}
		m_selected = selected;
		// Only what was set here is taken back: a controller has the real card.
		if (std::exchange(m_orders_seen, orders_seen) != orders_seen)
		{
			constexpr u32 Shift = (OrdersSeenOffset & 3) * 8;
			u32 word = 0;
			if (guest.read.word(hud + (OrdersSeenOffset & ~3u), &word))
				guest.write(hud + (OrdersSeenOffset & ~3u), (word & ~(0xFFu << Shift)) | (static_cast<u32>(orders_seen) << Shift));
		}
	}

	MissionRecords& MissionRecords::Process()
	{
		return s_process_records;
	}
} // namespace AVPE
