// Mouse on AVP:E's menu and HUD items by where they were drawn. Fork-local.

#include "AVPE/NativeItemPointer.h"

#include "AVPE/EECallShuttle.h"
#include "AVPE/GuestObjects.h"
#include "AVPE/NativeDrawnItems.h"
#include "AVPE/NativeMenuItems.h"
#include "AVPE/NativePromptPlacement.h"
#include "AVPE/NativeUnitCommands.h"

#include <algorithm>
#include <iterator>
#include <vector>

namespace AVPE::NativeItemPointer
{
	namespace
	{
		// GMenuItem's virtual Focus(bool).
		inline constexpr u32 FocusMethod = 0xB8;
		inline constexpr u32 FocusedFlag = 0x20;

		Result Fail(Result result, const Status status, const char* const error)
		{
			result.status = status;
			result.error = error;
			return result;
		}

		// CPU thread.
		Result FindItem(const u32 menu, const float x, const float y, const bool commands_only = false)
		{
			Result result;
			std::vector<NativeMenuItems::PointTarget> targets;
			if (NativeMenuItems::ReadSelectableItems(menu, &targets, &result.error) != NativeMenuItems::Status::Success)
				return Fail(result, Status::GuestMemoryError, result.error);
			// The HUD also has gauges, frames and texts, which answer no input.
			if (commands_only)
			{
				std::erase_if(targets, [](const NativeMenuItems::PointTarget& target) {
					u32 hotkey = 0;
					return !GuestObjects::ReadWord(target.item + NativeMenuItems::ItemHotkeyOffset, &hotkey) || hotkey == 0;
				});
			}
			std::vector<u32> drawn;
			std::ranges::transform(targets, std::back_inserter(drawn), &NativeMenuItems::PointTarget::drawn);
			const auto target = std::ranges::find(
				targets, NativeDrawnItems::Process().ItemAt(drawn, x, y), &NativeMenuItems::PointTarget::drawn);
			result.item = target == targets.end() ? 0 : target->item;
			if (result.item == 0)
				return result;
			u32 flags = 0;
			if (!GuestObjects::ReadWord(result.item + NativeMenuItems::ItemFlagsOffset, &flags))
				return Fail(result, Status::GuestMemoryError, "the item under the pointer is unreadable");
			result.status = Status::Success;
			result.focused = (flags & FocusedFlag) != 0;
			return result;
		}

		Result FocusItem(EECallShuttle::Transaction& transaction, const Result& found)
		{
			u32 vtable = 0;
			u32 focus = 0;
			if (!GuestObjects::ReadWord(found.item, &vtable) || !GuestObjects::ReadWord(vtable + FocusMethod, &focus) ||
				!GuestObjects::IsPlausibleAddress(focus))
			{
				return Fail(found, Status::GuestMemoryError, "the item's focus method is unreadable");
			}
			const EECallShuttle::DeferredTicket ticket =
				transaction.QueueDeferred({.function = focus, .arguments = {found.item, 1, 0, 0}});
			// While an earlier call runs, the pointer's next position asks again.
			if (!ticket.Accepted() && ticket.status != EECallShuttle::Status::Busy)
				return Fail(found, Status::ShuttleFailure, ticket.error);
			return found;
		}
	} // namespace

	Result Point(const u32 menu, const float normalized_x, const float normalized_y)
	{
		Result result;
		EECallShuttle::RunTransaction([&](EECallShuttle::Transaction& transaction) {
			result = FindItem(menu, normalized_x, normalized_y);
			if (result.status == Status::Success && !result.focused)
				result = FocusItem(transaction, result);
		});
		return result;
	}

	bool ArmPlacedOrder(const u32 item)
	{
		u32 vtable = 0;
		if (!GuestObjects::ReadWord(item, &vtable) ||
			(vtable != Symbol::__vt__19GWaypointMoveButton && vtable != Symbol::__vt__12GGuardButton))
		{
			return false;
		}
		const PromptFrame frame = NativePromptPlacement::Process().Capture();
		const auto prompt = std::ranges::find(frame.prompts, item, &PromptRect::item);
		if (prompt == frame.prompts.end())
			return false;
		NativeUnitCommands::Process().Arm(prompt->key.letter);
		return true;
	}

	Result ClickHud(const float normalized_x, const float normalized_y)
	{
		Result result;
		EECallShuttle::RunTransaction([&](EECallShuttle::Transaction&) {
			u32 hud = 0;
			u32 menu = 0;
			if (GuestObjects::ReadWord(NativeUnitCommands::InGameMenuPointer, &hud) &&
				GuestObjects::IsPlausibleObject(hud) &&
				GuestObjects::ReadWord(hud + NativeUnitCommands::CurrentMenuOffset, &menu) &&
				GuestObjects::IsPlausibleObject(menu))
			{
				result = FindItem(menu, normalized_x, normalized_y, true);
			}
		});
		if (result.item == 0)
		{
			std::vector<u32> orders;
			for (const PromptRect& prompt : NativePromptPlacement::Process().Capture().prompts)
			{
				if (prompt.key.kind == PromptKey::Kind::Command)
					orders.push_back(prompt.item);
			}
			result.item = NativeDrawnItems::Process().ItemAt(orders, normalized_x, normalized_y);
			if (result.item == 0)
				return result;
			ArmPlacedOrder(result.item);
			result.status = Status::Success;
			return result;
		}
		if (result.status != Status::Success || ArmPlacedOrder(result.item))
			return result;
		const NativeMenuInput::Result activation = NativeMenuInput::ActivateItem(result.item);
		return activation.Succeeded() ? result : Fail(result, Status::ShuttleFailure, activation.error);
	}
} // namespace AVPE::NativeItemPointer
