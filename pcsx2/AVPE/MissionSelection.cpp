// Which units are selected, and the player's groups of them. Fork-local.

#include "AVPE/MissionSelection.h"

#include "AVPE/GuestObjects.h"
#include "AVPE/GuestSymbols.h"
#include "AVPE/MissionHudModel.h"
#include "AVPE/NativeDragSelect.h"
#include "AVPE/NativeWideView.h"

#include <lucent/log.h>

#include <algorithm>
#include <bit>
#include <functional>
#include <iterator>
#include <optional>
#include <utility>

namespace AVPE::MissionSelection
{
	namespace
	{
		using EECallShuttle::CallOf;

		// Beyond any edge of the picture; the guest cuts its box to the screen.
		constexpr float Outside = 1000.0f;

		bool ReadObject(const u32 address, u32* const object)
		{
			return GuestObjects::ReadWord(address, object) && GuestObjects::IsPlausibleObject(*object);
		}

		std::optional<Owners> FindOwners()
		{
			Owners owners;
			u32 world = 0;
			u32 vtable = 0;
			u32 growing = 0;
			if (!ReadObject(MissionHudModel::HudInstance, &owners.hud) || !ReadObject(MissionHudModel::PointerInstance, &owners.pointer) ||
				!ReadObject(MissionHudModel::WorldInstance, &world) || !ReadObject(world + MissionHudModel::PlayerOffset, &owners.player) ||
				!GuestObjects::ReadWord(owners.pointer, &vtable) || !GuestObjects::ReadWord(vtable + DeselectVirtual, &owners.deselect) ||
				!GuestObjects::ReadWord(vtable + AddSelectVirtual, &owners.add_select) ||
				!GuestObjects::ReadWord(owners.pointer + NativeDragSelect::GrowingOffset, &growing) || (growing & 0xFF) != 0)
			{
				return std::nullopt;
			}
			return owners;
		}

		// Not while the player draws a box.
		void Run(const std::function<std::vector<EECallShuttle::Request>(EECallShuttle::Transaction&, const Owners&)>& calls)
		{
			EECallShuttle::RunTransaction([&calls](EECallShuttle::Transaction& transaction) {
				const std::optional<Owners> owners = FindOwners();
				if (!owners.has_value())
					return;
				std::vector<EECallShuttle::Request> requests = calls(transaction, *owners);
				if (requests.empty())
					return;
				const EECallShuttle::DeferredTicket ticket = transaction.QueueDeferredInOrder(std::move(requests));
				if (!ticket.Accepted())
					lucent::warn("avpe-mission-hud", "the selection was not changed: {}", ticket.error);
			});
		}

		std::vector<u32> ReadGroup(const u32 player, const u32 group)
		{
			const u32 array = player + MissionHudModel::GroupsOffset + group * MissionHudModel::GroupStride;
			u32 data = 0;
			u32 count = 0;
			std::vector<u32> members;
			if (!GuestObjects::ReadWord(array, &data) || !GuestObjects::ReadWord(array + 4, &count) || count > MissionHudModel::MaxUnits)
				return members;
			for (u32 index = 0; index < count; index++)
			{
				u32 handle = 0;
				if (GuestObjects::ReadWord(data + index * sizeof(u32), &handle))
					members.push_back(handle);
			}
			return members;
		}

		bool WriteBox(const u32 pointer, const float bottom)
		{
			const auto write = NativeDragSelect::Access::Guest().write;
			const auto put = [&write](const u32 address, const float value) { return write(address, std::bit_cast<u32>(value)); };
			return put(pointer + NativeDragSelect::BoxMinOffset, -Outside) && put(pointer + NativeDragSelect::BoxMinOffset + 4, -Outside) &&
			       put(pointer + NativeDragSelect::BoxMaxOffset, Outside) && put(pointer + NativeDragSelect::BoxMaxOffset + 4, bottom) &&
			       put(pointer + LastSelectionOffset, -Outside);
		}
	} // namespace

	std::vector<EECallShuttle::Request> SelectCalls(const std::vector<u32>& handles, const Owners& owners)
	{
		std::vector<EECallShuttle::Request> calls{CallOf(owners.deselect, owners.pointer)};
		for (const u32 handle : handles)
			calls.push_back(CallOf(owners.add_select, owners.pointer, handle));
		// As after a selection with the pointer: the menu that fits the units.
		calls.push_back(CallOf(Symbol::Refresh__11GInGameMenuFv, owners.hud));
		return calls;
	}

	std::vector<EECallShuttle::Request> AddToGroupCalls(
		const std::vector<u32>& selected, const std::vector<u32>& members, const u32 group, const Owners& owners)
	{
		// The guest makes a group of what is selected, so the members are selected for a moment.
		std::vector<EECallShuttle::Request> calls;
		for (const u32 member : members)
		{
			if (std::ranges::find(selected, member) == selected.end())
				calls.push_back(CallOf(owners.add_select, owners.pointer, member));
		}
		const bool widened = !calls.empty();
		calls.push_back(CallOf(Symbol::CreateGroup__14GPlayerManagerFi, owners.player, group));
		if (widened)
			std::ranges::move(SelectCalls(selected, owners), std::back_inserter(calls));
		return calls;
	}

	void Select(const std::vector<u32>& handles)
	{
		Run([&handles](EECallShuttle::Transaction&, const Owners& owners) { return SelectCalls(handles, owners); });
	}

	void AddToGroup(const std::vector<u32>& selected, const u32 group)
	{
		if (selected.empty())
			return;
		Run([&selected, group](EECallShuttle::Transaction& transaction, const Owners& owners) -> std::vector<EECallShuttle::Request> {
			// Drops the dead, whose handles are no units.
			if (!transaction.Call(CallOf(Symbol::MaintainGroups__14GPlayerManagerFv, owners.player)).Succeeded())
				return {};
			return AddToGroupCalls(selected, ReadGroup(owners.player, group), group, owners);
		});
	}

	void SelectOnScreen(const float bottom)
	{
		Run([bottom](EECallShuttle::Transaction&, const Owners& owners) -> std::vector<EECallShuttle::Request> {
			if (!WriteBox(owners.pointer, bottom * NativeWideView::FrameHeight))
				return {};
			return {CallOf(Symbol::SelectChanging__11GAvPPointerFbb, owners.pointer), CallOf(Symbol::Refresh__11GInGameMenuFv, owners.hud)};
		});
	}
} // namespace AVPE::MissionSelection
