// AVP:E native keyboard/mouse bridge. Fork-local; not for upstream PCSX2.

#include "AVPE/NativeInput.h"

#include "AVPE/GuestObjects.h"
#include "AVPE/GuestSymbols.h"
#include "AVPE/MissionHudModel.h"
#include "AVPE/MissionIntro.h"
#include "AVPE/MissionRecords.h"
#include "AVPE/NativeMouseButtons.h"
#include "AVPE/NativePointerMotion.h"

#include <mutex>

namespace AVPE::NativeInput
{
	static constexpr u32 SET_INPUT_TYPE = Symbol::SetInputType__11GAvPPointerFib;
	static constexpr u32 POINTER_SINGLETON = Symbol::pThe__11GAvPPointer;
	static constexpr u32 INPUT_TYPE_OFFSET = 0x224;
	static constexpr u32 SELECTION_ARRAY_OFFSET = 0x1B0;
	static constexpr u32 SELECTED_OBJECT_OFFSET = 0xA8;
	static constexpr u32 CURRENT_COMMAND_ID_OFFSET = 0x460;
	static constexpr u32 MAX_SELECTION_COUNT = 32;

	static std::mutex s_button_mutex;
	static bool s_primary_pressed = false;
	static bool s_secondary_pressed = false;

	static Result Fail(const Status status, const char* error)
	{
		return {.status = status, .error = error};
	}

	static bool ReadLivePointer(u32* pointer)
	{
		return GuestObjects::ReadWord(POINTER_SINGLETON, pointer) && GuestObjects::IsPlausibleObject(*pointer);
	}

	// Moving the pointer shows it: in an intro with the original HUD, and in a pause it stays on the menus. Pause Time has no
	// menu that would take the mouse instead.
	static bool IsMissionHeld()
	{
		u32 paused = 0;
		return MissionIntro::Runs() || (GuestObjects::ReadWord(MissionHudModel::PausedAddress, &paused) && (paused & 0xFF) != 0);
	}

	static bool ReadSelection(const u32 pointer, SelectionState* state)
	{
		*state = {};
		u32 array = 0;
		u32 data = 0;
		if (!GuestObjects::ReadWord(pointer + SELECTION_ARRAY_OFFSET, &array) ||
			!GuestObjects::IsPlausibleAddress(array) || !GuestObjects::ReadWord(array, &data) ||
			!GuestObjects::ReadWord(array + sizeof(u32), &state->count) ||
			state->count > MAX_SELECTION_COUNT)
		{
			return false;
		}
		if (state->count == 0 || !GuestObjects::IsPlausibleAddress(data) ||
			!GuestObjects::ReadWord(data, &state->selected_mark) ||
			!GuestObjects::IsPlausibleObject(state->selected_mark) ||
			!GuestObjects::ReadWord(state->selected_mark + SELECTED_OBJECT_OFFSET,
				&state->selected_object) ||
			!GuestObjects::IsPlausibleObject(state->selected_object))
		{
			state->selected_mark = 0;
			state->selected_object = 0;
			return true;
		}
		return GuestObjects::ReadWord(
			state->selected_object + CURRENT_COMMAND_ID_OFFSET, &state->command_id);
	}

	static Status TranslateMotionStatus(const NativePointerMotion::Status status)
	{
		switch (status)
		{
			case NativePointerMotion::Status::Success:
				return Status::Success;
			case NativePointerMotion::Status::InvalidCoordinates:
				return Status::InvalidCoordinates;
			case NativePointerMotion::Status::PointerUnavailable:
				return Status::PointerUnavailable;
			case NativePointerMotion::Status::ResolutionUnavailable:
				return Status::ResolutionUnavailable;
			case NativePointerMotion::Status::GuestMemoryError:
				return Status::GuestMemoryError;
			case NativePointerMotion::Status::ShuttleFailure:
			default:
				return Status::ShuttleFailure;
		}
	}

	static Result MoveOnCPUThread(
		EECallShuttle::Transaction& transaction, const float normalized_x, const float normalized_y)
	{
		u32 pointer = 0;
		if (!ReadLivePointer(&pointer))
		{
			return Fail(Status::PointerUnavailable, "live AVP:E pointer singleton is null or implausible");
		}
		if (IsMissionHeld())
			return Fail(Status::PointerUnavailable, "the mission is paused or its intro runs");

		EECallShuttle::Request selector_request{.function = SET_INPUT_TYPE};
		selector_request.arguments = {pointer, 1, 0, 0};
		const EECallShuttle::Result selector_call = transaction.Call(selector_request);
		if (!selector_call.Succeeded())
		{
			Result result = Fail(Status::ShuttleFailure, selector_call.error);
			result.shuttle_status = selector_call.status;
			return result;
		}
		u32 selector_mode = 0;
		if (!GuestObjects::ReadWord(pointer + INPUT_TYPE_OFFSET, &selector_mode) || selector_mode != 1)
			return Fail(Status::SelectorModeRejected, "game did not retain absolute pointer mode");

		const NativePointerMotion::Result motion =
			NativePointerMotion::MoveAbsolute(transaction, pointer, normalized_x, normalized_y);
		if (!motion.Succeeded())
		{
			Result result = Fail(TranslateMotionStatus(motion.status), motion.error);
			result.shuttle_status = motion.shuttle_status;
			result.pointer = pointer;
			result.staging_address = motion.staging_address;
			result.stack_restored = motion.stack_restored;
			return result;
		}

		return {
			.status = Status::Success,
			.shuttle_status = motion.shuttle_status,
			.screen_x = motion.screen_x,
			.screen_y = motion.screen_y,
			.observed_x = motion.observed_x,
			.observed_y = motion.observed_y,
			.pointer = pointer,
			.staging_address = motion.staging_address,
			.elapsed_cycles = selector_call.elapsed_cycles + motion.elapsed_cycles,
			.stack_restored = motion.stack_restored,
		};
	}

	Result MoveAbsolute(const float normalized_x, const float normalized_y)
	{
		if (!NativePointerMotion::CoordinatesAreValid(normalized_x, normalized_y))
		{
			return Fail(Status::InvalidCoordinates, "normalized coordinates must be finite values in 0..1");
		}

		Result result;
		EECallShuttle::RunTransaction(
			[&result, normalized_x, normalized_y](EECallShuttle::Transaction& transaction) {
				result = MoveOnCPUThread(transaction, normalized_x, normalized_y);
			});
		return result;
	}

	static ButtonResult FailButton(
		const Status status, const MouseButton button, const ButtonEdge edge, const char* error)
	{
		return {.status = status, .button = button, .edge = edge, .error = error};
	}

	ButtonResult ApplyButtonEdge(const MouseButton button, const ButtonEdge edge, const SelectionMode mode)
	{
		std::lock_guard lock(s_button_mutex);
		if (mode != SelectionMode::Replace && (button != MouseButton::Primary || edge != ButtonEdge::Release))
		{
			return FailButton(Status::InvalidButtonEdge, button, edge, "only a primary release takes a selection mode");
		}
		bool& pressed = button == MouseButton::Primary ? s_primary_pressed : s_secondary_pressed;
		if (pressed == (edge == ButtonEdge::Press))
		{
			return FailButton(Status::InvalidButtonEdge, button, edge,
				pressed ? "button is already pressed" : "button is not pressed");
		}

		ButtonResult result;
		EECallShuttle::RunTransaction([&result, button, edge, mode](EECallShuttle::Transaction& transaction) {
			result.button = button;
			result.edge = edge;
			if (!ReadLivePointer(&result.pointer))
			{
				result.status = Status::PointerUnavailable;
				result.error = "live AVP:E pointer singleton is null or implausible";
				return;
			}
			if (edge == ButtonEdge::Press && IsMissionHeld())
			{
				result.status = Status::PointerUnavailable;
				result.error = "the mission is paused or its intro runs";
				return;
			}
			if (!ReadSelection(result.pointer, &result.before))
			{
				result.status = Status::GuestMemoryError;
				result.error = "game selection container is invalid or unreadable";
				return;
			}

			NativeMouseButtons::Frame frame{.pointer = result.pointer};
			u32 input_device = 0;
			if (!GuestObjects::ReadWord(NativeMouseButtons::InGameMenuSingleton, &frame.in_game_menu) ||
				!GuestObjects::ReadWord(NativeInputCallbacks::InputDeviceSingleton, &input_device) ||
				!GuestObjects::IsPlausibleObject(input_device) ||
				!NativeInputCallbacks::ReadRegistry(input_device, {}, &frame.registry))
			{
				result.status = Status::GuestMemoryError;
				result.error = "in-game menu or input callback registry is unreadable";
				return;
			}
			std::vector<EECallShuttle::Request> calls =
				NativeMouseButtons::Process().Calls(button, edge, mode, frame, {});
			if (!calls.empty())
			{
				const EECallShuttle::DeferredTicket ticket = transaction.QueueDeferredInOrder(std::move(calls));
				result.shuttle_status = ticket.status;
				if (!ticket.Accepted())
				{
					result.status = Status::ShuttleFailure;
					result.error = ticket.error;
					return;
				}
				result.deferred_call_id = ticket.id;
				if (button == MouseButton::Primary && edge == ButtonEdge::Release && mode == SelectionMode::Toggle)
					MissionRecords::Process().ExpectAdded();
			}
			result.status = Status::Success;
		});
		if (result.Succeeded())
			pressed = edge == ButtonEdge::Press;
		return result;
	}

	void ResetAfterStateLoad()
	{
		std::lock_guard lock(s_button_mutex);
		s_primary_pressed = false;
		s_secondary_pressed = false;
	}
} // namespace AVPE::NativeInput
