// AVP:E native menu-action bridge. Fork-local; not for upstream PCSX2.

#include "AVPE/NativeMenuInput.h"

#include "AVPE/AVPE.h"
#include "AVPE/ControlsPage.h"
#include "AVPE/GuestObjects.h"
#include "AVPE/GuestSymbols.h"
#include "AVPE/MissionHudModel.h"
#include "AVPE/NativeAttractInput.h"
#include "AVPE/NativeInputCallbacks.h"
#include "AVPE/NativeInputDispatch.h"
#include "AVPE/NativeMenuItems.h"
#include "AVPE/NativeMovieInput.h"
#include "AVPE/NativePadReadiness.h"
#include "AVPE/NativePointerMotion.h"
#include "AVPE/NativePromptKeys.h"
#include "AVPE/NativePromptPlacement.h"
#include "R5900.h"

#include <array>
#include <atomic>
#include <optional>
#include <string>

namespace AVPE::NativeMenuInput
{
	static constexpr u32 MISSION_GOALS_MENU_SINGLETON = Symbol::pThe__17GMissionGoalsMenu;
	static constexpr u32 MISSION_GOALS_MENU_VTABLE = Symbol::__vt__17GMissionGoalsMenu;
	static constexpr u32 FOCUSED_ITEM_HANDLE_OFFSET = 0x26C;
	static constexpr u32 CALLBACK_STRIDE = NativeInputCallbacks::Stride;
	static constexpr u32 CALLBACK_OWNER_OFFSET = NativeInputCallbacks::OwnerOffset;
	static constexpr u32 CALLBACK_FUNCTION_OFFSET = NativeInputCallbacks::DirectFunctionOffset;
	static constexpr u32 MENU_INPUT = Symbol::Input__5GMenuF12InputActions;
	static constexpr u32 INPUT_PROCESS = Symbol::Process__12GInputDeviceFv;
	static constexpr u32 MENU_ITEM_FOCUS = Symbol::Focus__9GMenuItemFb;
	static constexpr u32 MENU_ITEM_FOCUS_VTABLE_OFFSET = 0xB8;
	static constexpr u32 MENU_ITEM_ACTION_OFFSET = 0x110;
	static constexpr u32 MENU_ITEM_TEXT_OFFSET = 0x148;
	static constexpr u32 MENU_CANCEL_VTABLE_OFFSET = 0xFC;
	static constexpr u32 MENU_POINTER_FOCUS_HANDLE_OFFSET = 0x1AC;
	static constexpr u32 MENU_POINTER_ACTION = Symbol::Input_Action__10GfsPointerFP10CInputData;
	static constexpr u32 GET_MENU_ITEM = Symbol::GetMenuItem__10GfsPointerFRC7CVectorb;
	static constexpr u32 UPDATE_POINTER_POSITION_ABSOLUTE = Symbol::Input_UpdatePositionAbsolute__10GfsPointerFP10CInputData;
	static constexpr u32 GET_MENU_ITEM_VTABLE_OFFSET = 0xD4;
	static constexpr u32 UPDATE_POINTER_ABSOLUTE_VTABLE_OFFSET = 0xDC;
	static constexpr u32 POINTER_ACTION_VTABLE_OFFSET = 0xE0;
	static constexpr u32 POINTER_CHECK_VTABLE_OFFSET = 0xCC;
	static constexpr u32 POINTER_UPDATE_VTABLE_FUNCTION = Symbol::Input_UpdatePosition__11GAvPPointerFP10CInputData;
	static constexpr std::array<u32, 6> MENU_CALLBACKS = {
		Symbol::InputActivate__5GMenuFP10CInputData,
		Symbol::InputRight__5GMenuFP10CInputData,
		Symbol::InputLeft__5GMenuFP10CInputData,
		Symbol::InputDown__5GMenuFP10CInputData,
		Symbol::InputUp__5GMenuFP10CInputData,
		Symbol::InputAnalog__5GMenuFP10CInputData,
	};
	static constexpr std::array<u32, 5> MENU_ACTION_CALLBACKS = {
		Symbol::InputUp__5GMenuFP10CInputData,
		Symbol::InputDown__5GMenuFP10CInputData,
		Symbol::InputLeft__5GMenuFP10CInputData,
		Symbol::InputRight__5GMenuFP10CInputData,
		Symbol::InputActivate__5GMenuFP10CInputData,
	};

	struct ActiveMenu
	{
		u32 object = 0;
		u32 conflicting_object = 0;
		u32 callback_count = 0;
		Source source = Source::None;
		u32 callback = 0;
		u32 pointer_check = 0;
		std::array<u32, MENU_ACTION_CALLBACKS.size()> action_callbacks{};
	};

	struct PendingReadyAction
	{
		std::atomic_bool armed{false};
		std::atomic<u64> next_id{1};
		std::atomic<u64> id{0};
		std::atomic<u64> dispatched_id{0};
		std::atomic<u64> rejected_id{0};
		std::atomic<u32> menu_vtable{0};
		std::atomic<u32> focused_item_action{0};
		std::atomic<u8> action{static_cast<u8>(Action::Up)};
	};

	PendingReadyAction s_pending_ready_action;

	static u32 CallbackFunctionForAction(const Action action)
	{
		const size_t index = static_cast<size_t>(action);
		return index < MENU_ACTION_CALLBACKS.size() ? MENU_ACTION_CALLBACKS[index] : 0;
	}

	using CallbackRegistry = NativeInputCallbacks::Registry;

	static std::string HexWord(const u32 value)
	{
		constexpr char hex[] = "0123456789abcdef";
		std::string text;
		text.reserve(8);
		for (u32 shift = 28;; shift -= 4)
		{
			text += hex[(value >> shift) & 0xf];
			if (shift == 0)
				break;
		}
		return text;
	}

	static u32 PhysicalInputMaskForAction(const Action action)
	{
		switch (action)
		{
			case Action::Up:
				return 1u << 0;
			case Action::Down:
				return 1u << 2;
			case Action::Left:
				return 1u << 3;
			case Action::Right:
				return 1u << 1;
			case Action::Activate:
				return 1u << 6;
			case Action::Cancel:
				return 0;
		}
		return 0;
	}

	static bool IsMenuCallback(const u32 function)
	{
		for (const u32 candidate : MENU_CALLBACKS)
		{
			if (candidate == function)
				return true;
		}
		return false;
	}

	static void RecordMenuActionCallback(ActiveMenu* active, const u32 callback, const u32 function)
	{
		for (size_t index = 0; index < MENU_ACTION_CALLBACKS.size(); ++index)
		{
			if (MENU_ACTION_CALLBACKS[index] == function && active->action_callbacks[index] == 0)
			{
				active->action_callbacks[index] = callback;
				return;
			}
		}
	}

	static Status ReadCallbackRegistry(CallbackRegistry* registry, const char** error)
	{
		*registry = {};
		u32 input_device = 0;
		if (!GuestObjects::ReadWord(NativeInputCallbacks::InputDeviceSingleton, &input_device) ||
			!GuestObjects::IsPlausibleObject(input_device) ||
			!NativeInputCallbacks::ReadRegistry(input_device, {}, registry))
		{
			*error = "game input callback registry is invalid or unreadable";
			return Status::GuestMemoryError;
		}
		if (registry->count == 0)
		{
			*error = "no active game input callbacks are registered";
			return Status::MenuUnavailable;
		}
		return Status::Success;
	}

	// "Press ... to Continue" at a mission's end has one button and takes no navigation, so its callbacks do not tell it.
	static u32 FindContinueMessage()
	{
		u32 hud = 0;
		u32 menu = 0;
		u32 vtable = 0;
		return GuestObjects::ReadWord(MissionHudModel::HudInstance, &hud) && GuestObjects::IsPlausibleObject(hud) &&
		               GuestObjects::ReadWord(hud + MissionHudModel::CurrentMenuOffset, &menu) &&
		               GuestObjects::IsPlausibleObject(menu) && GuestObjects::ReadWord(menu, &vtable) &&
		               vtable == ContinueMessageVtable ?
		           menu :
		           0;
	}

	static Status FindActiveMenu(ActiveMenu* active, const char** error)
	{
		*active = {};
		CallbackRegistry registry;
		const Status registry_status = ReadCallbackRegistry(&registry, error);
		active->callback_count = registry.count;
		if (registry_status != Status::Success && registry_status != Status::MenuUnavailable)
			return registry_status;

		if (registry_status == Status::Success)
		{
			for (u32 i = 0; i < registry.count; ++i)
			{
				const u32 callback = registry.entries + i * CALLBACK_STRIDE;
				u32 function = 0;
				if (!GuestObjects::ReadWord(callback + CALLBACK_FUNCTION_OFFSET, &function))
				{
					*error = "game input callback entry is unreadable";
					return Status::GuestMemoryError;
				}
				if (!IsMenuCallback(function))
					continue;

				u32 owner_handle = 0;
				u32 owner = 0;
				if (!GuestObjects::ReadWord(callback + CALLBACK_OWNER_OFFSET, &owner_handle))
				{
					*error = "menu callback owner handle is unreadable";
					return Status::GuestMemoryError;
				}
				// The game drops a deleted menu's callbacks only when their input next fires.
				if (GuestObjects::IsFreedHandle(owner_handle))
					continue;
				if (!GuestObjects::ResolveHandle(owner_handle, &owner))
				{
					*error = "menu callback owner handle is invalid";
					return Status::GuestMemoryError;
				}
				if (active->object != 0 && active->object != owner)
				{
					active->conflicting_object = owner;
					active->source = Source::CallbackRegistry;
					*error = "more than one game menu owns active navigation callbacks";
					return Status::AmbiguousMenu;
				}
				active->object = owner;
				RecordMenuActionCallback(active, callback, function);
			}
		}

		u32 mission_goals_menu = 0;
		u32 mission_goals_vtable = 0;
		if (active->object == 0 &&
			(!GuestObjects::ReadWord(MISSION_GOALS_MENU_SINGLETON, &mission_goals_menu) ||
				(mission_goals_menu != 0 &&
					!GuestObjects::ReadWord(mission_goals_menu, &mission_goals_vtable))))
		{
			*error = "mission-goals menu identity is unreadable";
			return Status::GuestMemoryError;
		}

		active->source = IdentifyMenuSource(active->object, mission_goals_menu, mission_goals_vtable);
		if (active->source == Source::CallbackRegistry)
			return Status::Success;
		if (active->source == Source::MissionGoalsLoad)
		{
			active->object = mission_goals_menu;
			return Status::Success;
		}
		if (mission_goals_menu != 0)
		{
			*error = "mission-goals menu identity does not match the grounded class";
			return Status::GuestMemoryError;
		}
		if (const u32 message = FindContinueMessage(); message != 0)
		{
			active->object = message;
			active->source = Source::CallbackRegistry;
			return Status::Success;
		}
		*error = "no active game menu owns navigation callbacks";
		return Status::MenuUnavailable;
	}

	Source IdentifyMenuSource(
		const u32 callback_menu, const u32 mission_goals_menu, const u32 mission_goals_vtable)
	{
		if (callback_menu != 0)
			return Source::CallbackRegistry;
		if (mission_goals_menu != 0 && mission_goals_vtable == MISSION_GOALS_MENU_VTABLE)
			return Source::MissionGoalsLoad;
		return Source::None;
	}

	const char* SourceName(const Source source)
	{
		switch (source)
		{
			case Source::CallbackRegistry:
				return "callback-registry";
			case Source::MissionGoalsLoad:
				return "mission-goals-load";
			case Source::AttractCancellation:
				return "attract-cancellation";
			case Source::MovieCancellation:
				return "movie-cancellation";
			case Source::LoadErrorConfirmation:
				return "load-error-confirmation";
			case Source::IntroSkip:
				return "intro-skip";
			case Source::None:
			default:
				return "none";
		}
	}

	static Status FindMenuPointer(ActiveMenu* active, const char** error)
	{
		*active = {};
		CallbackRegistry registry;
		const Status registry_status = ReadCallbackRegistry(&registry, error);
		active->callback_count = registry.count;
		if (registry_status != Status::Success)
			return registry_status == Status::MenuUnavailable ? Status::PointerUnavailable : registry_status;

		for (u32 i = 0; i < registry.count; ++i)
		{
			const u32 callback = registry.entries + i * CALLBACK_STRIDE;
			u32 owner_handle = 0;
			u32 owner = 0;
			u32 vtable = 0;
			u32 get_menu_item = 0;
			u32 update_position_absolute = 0;
			u32 action = 0;
			u32 pointer_check = 0;
			std::array<u32, 3> member{};
			u32 pointer_update = 0;
			if (!GuestObjects::ReadWord(callback + CALLBACK_OWNER_OFFSET, &owner_handle) ||
				!GuestObjects::ResolveHandle(owner_handle, &owner) || owner == 0 ||
				!GuestObjects::ReadWord(owner, &vtable) || !GuestObjects::IsPlausibleAddress(vtable) ||
				!GuestObjects::ReadWord(vtable + GET_MENU_ITEM_VTABLE_OFFSET, &get_menu_item) ||
				!GuestObjects::ReadWord(
					vtable + UPDATE_POINTER_ABSOLUTE_VTABLE_OFFSET, &update_position_absolute) ||
				!GuestObjects::ReadWord(vtable + POINTER_ACTION_VTABLE_OFFSET, &action) ||
				!GuestObjects::ReadWord(vtable + POINTER_CHECK_VTABLE_OFFSET, &pointer_check) ||
				!GuestObjects::ReadBytes(callback + 0x0C, member.data(), sizeof(member)) ||
				member[2] != 0 || member[1] == 0 || (member[1] & 3) != 0 ||
				!GuestObjects::ReadWord(vtable + member[1], &pointer_update) ||
				get_menu_item != GET_MENU_ITEM ||
				update_position_absolute != UPDATE_POINTER_POSITION_ABSOLUTE ||
				action != MENU_POINTER_ACTION || !GuestObjects::IsPlausibleAddress(pointer_check) ||
				pointer_update != POINTER_UPDATE_VTABLE_FUNCTION)
			{
				continue;
			}
			if (active->object != 0 && active->object != owner)
			{
				*error = "more than one menu-capable pointer owns active input callbacks";
				return Status::AmbiguousPointer;
			}
			active->object = owner;
			active->callback = callback;
			active->pointer_check = pointer_check;
		}

		if (active->object == 0)
		{
			*error = "no active menu-capable pointer owns input callbacks";
			return Status::PointerUnavailable;
		}
		return Status::Success;
	}

	static bool ReadFocus(const u32 menu, FocusState* focus)
	{
		*focus = {};
		if (!GuestObjects::ReadWord(menu + FOCUSED_ITEM_HANDLE_OFFSET, &focus->handle))
			return false;
		// A menu that only waits for a key, such as "Profile Created!", focuses nothing.
		if (focus->handle == 0)
			return true;
		if (!GuestObjects::ResolveHandle(focus->handle, &focus->object) ||
			!GuestObjects::ReadWord(focus->object, &focus->vtable) ||
			!GuestObjects::IsPlausibleAddress(focus->vtable) ||
			!GuestObjects::ReadWord(focus->object + MENU_ITEM_TEXT_OFFSET, &focus->text_address))
			return false;
		focus->name_valid = NativeMenuItems::ReadItemName(focus->object, &focus->name);
		return true;
	}

	static bool ReadObjectVtable(const u32 object, u32* vtable)
	{
		return GuestObjects::IsPlausibleObject(object) &&
		       GuestObjects::ReadWord(object, vtable) &&
		       GuestObjects::IsPlausibleAddress(*vtable);
	}
	static bool ReadPointerFocus(const u32 pointer, FocusState* focus)
	{
		*focus = {};
		return GuestObjects::ReadWord(pointer + MENU_POINTER_FOCUS_HANDLE_OFFSET, &focus->handle) &&
		       GuestObjects::ResolveHandle(focus->handle, &focus->object);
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
			case NativePointerMotion::Status::GuestMemoryError:
				return Status::GuestMemoryError;
			case NativePointerMotion::Status::ResolutionUnavailable:
				return Status::ResolutionUnavailable;
			case NativePointerMotion::Status::ShuttleFailure:
			default:
				return Status::ShuttleFailure;
		}
	}

	static bool ReadCancelHandler(const u32 menu, u32* handler)
	{
		u32 vtable = 0;
		return GuestObjects::ReadWord(menu, &vtable) &&
		       GuestObjects::IsPlausibleAddress(vtable) &&
		       GuestObjects::ReadWord(vtable + MENU_CANCEL_VTABLE_OFFSET, handler) &&
		       GuestObjects::IsPlausibleAddress(*handler);
	}

	static bool ReadFocusedItemAction(const u32 item, u32* action)
	{
		return GuestObjects::IsPlausibleObject(item) &&
		       GuestObjects::ReadWord(item + MENU_ITEM_ACTION_OFFSET, action);
	}

	static void InspectOnCPUThread(Result* result, ActiveMenu* active_result = nullptr)
	{
		ActiveMenu active;
		result->status = FindActiveMenu(&active, &result->error);
		result->callback_count = active.callback_count;
		result->menu = active.object;
		result->conflicting_menu = active.conflicting_object;
		result->source = active.source;
		if ((result->menu != 0 && !ReadObjectVtable(result->menu, &result->menu_vtable)) ||
			(result->conflicting_menu != 0 &&
				!ReadObjectVtable(result->conflicting_menu, &result->conflicting_menu_vtable)))
		{
			result->status = Status::GuestMemoryError;
			result->error = "active game menu vtable is invalid or unreadable";
			return;
		}
		if (result->status != Status::Success)
			return;
		if (active_result)
			*active_result = active;
		if (result->source == Source::MissionGoalsLoad)
			result->status = NativeMenuItems::FindMissionGoalsExitItem(
				result->menu, &result->action_target, &result->error);
		else
		{
			if (!ReadFocus(result->menu, &result->before))
			{
				result->status = Status::GuestMemoryError;
				result->error = "focused game menu item is invalid or unreadable";
				return;
			}
			result->action_target = result->before.object;
		}
		if (result->status == Status::Success)
			result->focused_item_action_valid =
				ReadFocusedItemAction(result->action_target, &result->focused_item_action);
	}

	static bool AcceptCallResult(Result* result, const EECallShuttle::Result& call)
	{
		result->shuttle_status = call.status;
		result->elapsed_cycles += call.elapsed_cycles;
		result->stopped_pc = call.stopped_pc;
		result->last_avpe_text_pc = call.last_avpe_text_pc;
		result->stack_restored = result->stack_restored && call.stack_restored;
		if (call.Succeeded())
			return true;
		result->status = call.status == EECallShuttle::Status::GuestMemoryError ?
		                     Status::GuestMemoryError :
		                     Status::ShuttleFailure;
		result->error = call.error;
		return false;
	}

	static void AcceptTicket(Result* result, const EECallShuttle::DeferredTicket& ticket)
	{
		result->shuttle_status = ticket.status;
		result->deferred_call_id = ticket.id;
		result->deferred = ticket.Accepted();
		if (ticket.Accepted())
		{
			result->status = Status::Success;
			return;
		}
		result->status = ticket.status == EECallShuttle::Status::GuestMemoryError ? Status::GuestMemoryError : Status::ShuttleFailure;
		result->error = ticket.error;
	}

	static bool PrepareMissionGoalsActivation(
		Result* result, EECallShuttle::Transaction& transaction, const Action action)
	{
		if (result->source != Source::MissionGoalsLoad || action != Action::Activate)
			return true;

		u32 exit_vtable = 0;
		u32 focus_handler = 0;
		if (!GuestObjects::ReadWord(result->action_target, &exit_vtable) ||
			!GuestObjects::ReadWord(exit_vtable + MENU_ITEM_FOCUS_VTABLE_OFFSET, &focus_handler) ||
			focus_handler != MENU_ITEM_FOCUS)
		{
			result->status = Status::GuestMemoryError;
			result->error = "mission-goals exit item has an unexpected focus handler";
			return false;
		}

		EECallShuttle::Request focus_request{.function = focus_handler};
		focus_request.arguments = {
			result->action_target,
			1,
			0,
			0,
		};
		const EECallShuttle::Result focus_call = transaction.Call(focus_request);
		if (!AcceptCallResult(result, focus_call))
			return false;
		if (!ReadFocus(result->menu, &result->before) || result->before.object != result->action_target)
		{
			result->status = Status::FocusUnavailable;
			result->error = "mission-goals exit focus did not resolve to the grounded object";
			return false;
		}
		return true;
	}

	static void QueueRegisteredAction(Result* result, const NativeInputCallbacks::Target& target)
	{
		const NativeInputDispatch::Result queue = NativeInputDispatch::QueueMenuAction(
			{.target = target.object, .callback = target.callback, .function = target.function});
		result->dispatch_action_id = queue.id;
		result->deferred = queue.Succeeded();
		if (!queue.Succeeded())
		{
			result->status = queue.status == NativeInputDispatch::Status::Busy ?
			                     Status::ShuttleFailure :
			                     Status::GuestMemoryError;
			result->error = queue.error;
			return;
		}
		result->status = Status::Success;
	}

	static bool TryMovieCancellation(Result* result)
	{
		const auto movie = NativeMovieInput::RequestOnCPUThread();
		if (movie.admission == NativeMovieInput::Admission::Absent)
			return false;
		*result = Result{.action = result->action};
		result->source = Source::MovieCancellation;
		result->handler = NativeMovieInput::AbortFunction;
		result->movie_action_id = movie.action.id;
		result->action_target = movie.action.player;
		result->awaiting_readiness = movie.admission == NativeMovieInput::Admission::Accepted;
		result->status = result->awaiting_readiness ? Status::Success : Status::FocusUnavailable;
		result->error = movie.error;
		return true;
	}

	static bool TryAttractCancellation(Result* result)
	{
		CallbackRegistry registry;
		const char* error = "";
		if (ReadCallbackRegistry(&registry, &error) != Status::Success)
			return false; // Preserve the existing menu/modal discovery result.
		const NativeAttractInput::Result attract =
			NativeAttractInput::FindCancellation(registry.entries, registry.count);
		if (attract.status == NativeAttractInput::Status::Absent)
			return false;
		if (attract.status != NativeAttractInput::Status::Available)
		{
			result->status = attract.status == NativeAttractInput::Status::Invalid ?
			                     Status::GuestMemoryError :
			                     Status::AmbiguousMenu;
			result->error = attract.error;
			return true;
		}
		// One activation cancels attract mode only. A later user action may
		// activate the title after the guest removes its attract registrations.
		*result = Result{.action = result->action};
		result->source = Source::AttractCancellation;
		result->callback_count = registry.count;
		result->handler = attract.target.function;
		result->action_target = attract.target.object;
		QueueRegisteredAction(result, attract.target);
		return true;
	}

	// The modal registers only a button callback, so no dispatch runs to carry an injected
	// one; Input_Exit is a leaf that clears the modal's loop flag, safe to call directly.
	static bool TryLoadErrorConfirmation(Result* result, EECallShuttle::Transaction& transaction)
	{
		CallbackRegistry registry;
		const char* error = "";
		if (ReadCallbackRegistry(&registry, &error) != Status::Success)
			return false;
		NativeInputCallbacks::Target target;
		if (!NativeInputCallbacks::FindRegistered(
				registry.entries, registry.count, LoadErrorMenuVtable, LoadErrorExitFunction, &target, {}))
			return false;
		*result = Result{.action = result->action};
		result->source = Source::LoadErrorConfirmation;
		result->callback_count = registry.count;
		result->handler = target.function;
		result->action_target = target.object;
		if (AcceptCallResult(result, transaction.Call({.function = target.function, .arguments = {target.object, 0, 0, 0}})))
			result->status = Status::Success;
		return true;
	}

	// The guest dispatches input only on pad events, so a queued callback would wait for one;
	// HotKeyActivate ignores its input data. It enters the title's sound work, so it runs between two
	// frames under the guest's own scheduler, never at once.
	static bool TryIntroSkip(Result* result, EECallShuttle::Transaction& transaction)
	{
		CallbackRegistry registry;
		const char* error = "";
		if (ReadCallbackRegistry(&registry, &error) != Status::Success)
			return false;
		NativeInputCallbacks::Target target;
		if (!NativeInputCallbacks::FindRegistered(
				registry.entries, registry.count, IntroSkipButtonVtable, NativeInputCallbacks::MenuItemHotKeyActivate, &target, {}))
			return false;
		*result = Result{.action = result->action};
		result->source = Source::IntroSkip;
		result->callback_count = registry.count;
		result->handler = target.function;
		result->action_target = target.object;
		AcceptTicket(result, transaction.QueueDeferred(EECallShuttle::CallOf(target.function, target.object)));
		return true;
	}

	// The button that answers Enter in a menu whose focused item has no key of its own.
	static bool FindMenuActivation(
		const CallbackRegistry& registry, const Result& menu, NativeInputCallbacks::Target* const button)
	{
		// The Dropship Uplink's rows are chosen by its Select button.
		if (menu.menu_vtable == Symbol::__vt__13GOrderingMenu)
		{
			return NativeInputCallbacks::FindRegistered(registry.entries, registry.count,
				Symbol::__vt__21GOrderingSelectButton, NativeInputCallbacks::MenuItemHotKeyActivate, button, {});
		}
		// A message with nothing to choose has only its "Press ... To Continue".
		const char* error = "";
		return menu.before.object == 0 &&
		       NativeMenuItems::FindHotkeyItem(registry.entries, registry.count, menu.menu,
				   NativePromptKeys::FrontEndSelect, button, &error) == Status::Success;
	}

	static void QueueCallbackRegistryAction(Result* result, const ActiveMenu& active, const Action action)
	{
		if (result->source != Source::CallbackRegistry || action == Action::Cancel)
		{
			result->status = Status::FocusUnavailable;
			result->error = "native actions require a registered non-cancel menu callback";
			return;
		}

		u32 target = result->menu;
		u32 callback = 0;
		if (action == Action::Activate || action == Action::Left || action == Action::Right)
		{
			CallbackRegistry registry;
			const Status registry_status = ReadCallbackRegistry(&registry, &result->error);
			if (registry_status != Status::Success)
			{
				result->status = registry_status;
				return;
			}
			NativeInputCallbacks::Target hotkey;
			const Status hotkey_status = action == Action::Activate ?
			                                 NativeMenuItems::FindActivationCallback(registry.entries, registry.count,
												 result->menu, result->before.object, &hotkey, &result->error) :
			                                 NativeMenuItems::FindAdjustmentCallback(registry.entries, registry.count,
												 result->menu, result->before.object, action, &hotkey, &result->error);
			if (hotkey_status != Status::Success && hotkey_status != Status::FocusUnavailable)
			{
				result->status = hotkey_status;
				return;
			}
			if (hotkey_status == Status::Success ||
				(action == Action::Activate && FindMenuActivation(registry, *result, &hotkey)))
			{
				target = hotkey.object;
				callback = hotkey.callback;
				result->handler = hotkey.function;
				result->action_target = hotkey.object;
			}
		}
		if (callback == 0)
		{
			result->error = "";
			callback = active.action_callbacks[static_cast<size_t>(action)];
			result->handler = CallbackFunctionForAction(action);
		}
		if (callback == 0 || result->handler == 0)
		{
			result->status = Status::FocusUnavailable;
			result->error = "active menu has no exact registered callback for this action";
			return;
		}
		QueueRegisteredAction(result, {.object = target, .callback = callback, .function = result->handler});
	}

	static void QueueRegisteredCancellation(Result* result)
	{
		CallbackRegistry registry;
		result->status = ReadCallbackRegistry(&registry, &result->error);
		if (result->status != Status::Success)
			return;
		NativeInputCallbacks::Target target;
		result->status = NativeMenuItems::FindCancellationCallback(
			registry.entries, registry.count, result->menu, &target, &result->error);
		if (result->status != Status::Success)
			return;
		result->handler = target.function;
		result->action_target = target.object;
		QueueRegisteredAction(result, target);
	}

	u32 ActiveMenuObject()
	{
		ActiveMenu active;
		const char* error = "";
		return FindActiveMenu(&active, &error) == Status::Success ? active.object : 0;
	}

	Result Inspect()
	{
		Result result;
		EECallShuttle::RunTransaction(
			[&result](EECallShuttle::Transaction&) { InspectOnCPUThread(&result); });
		return result;
	}

	Action EffectiveAction(const Source source, const Action action, const u32 menu_vtable)
	{
		// There is no way back from it.
		if (menu_vtable == ContinueMessageVtable && action == Action::Cancel)
			return Action::Activate;
		// The game waits in the briefing for its exit item alone; cancelling would only hide the menu, for good.
		return source == Source::MissionGoalsLoad && action == Action::Cancel ? Action::Activate : action;
	}

	static void ActivateItemOnCPUThread(Result* result, const u32 item)
	{
		// The order panel registers item hotkeys but no navigation callbacks, so
		// no active menu is required; the synchronous mission-goals modal is excluded.
		InspectOnCPUThread(result);
		if (result->source == Source::MissionGoalsLoad)
		{
			result->status = Status::FocusUnavailable;
			result->error = "item activation does not run inside the mission-goals modal";
			return;
		}
		result->source = Source::CallbackRegistry;
		CallbackRegistry registry;
		result->status = ReadCallbackRegistry(&registry, &result->error);
		if (result->status != Status::Success)
			return;
		NativeInputCallbacks::Target target;
		result->status = NativeMenuItems::FindItemCallback(
			registry.entries, registry.count, item, &target, &result->error);
		if (result->status != Status::Success)
			return;
		result->handler = target.function;
		result->action_target = target.object;
		QueueRegisteredAction(result, target);
	}

	// A page without anything to choose, such as the Bestiary's stats or the pause time, owns no navigation. The words it shows
	// for Enter and Esc still have their items.
	static bool TryPromptedItem(Result* result, const Action action)
	{
		const std::optional<u32> item = NativePromptPlacement::Process().Capture().ItemForAction(action);
		if (!item.has_value())
			return false;
		Result activation{.action = action};
		ActivateItemOnCPUThread(&activation, *item);
		if (!activation.Succeeded())
			return false;
		*result = activation;
		return true;
	}

	Result Apply(const Action requested)
	{
		Result result{.action = requested};
		EECallShuttle::RunTransaction([&result, requested](EECallShuttle::Transaction& transaction) {
			Action action = requested;
			// Films, the attract demo and the intro end on either key.
			const bool leaves = action == Action::Activate || action == Action::Cancel;
			if (leaves && TryMovieCancellation(&result))
				return;
			ActiveMenu active;
			InspectOnCPUThread(&result, &active);
			action = ControlsPage::Process().ActionFor(EffectiveAction(result.source, requested, result.menu_vtable));
			if (leaves && result.source != Source::MissionGoalsLoad &&
				(TryAttractCancellation(&result) || TryLoadErrorConfirmation(&result, transaction)))
				return;
			if (leaves && result.status == Status::MenuUnavailable && TryIntroSkip(&result, transaction))
				return;
			if (leaves && result.status == Status::MenuUnavailable && TryPromptedItem(&result, action))
				return;
			if (result.status != Status::Success)
				return;
			if (!PrepareMissionGoalsActivation(&result, transaction, action))
				return;
			if (result.source == Source::CallbackRegistry && action == Action::Cancel)
			{
				QueueRegisteredCancellation(&result);
				return;
			}
			if (result.source == Source::CallbackRegistry && action != Action::Cancel)
			{
				QueueCallbackRegistryAction(&result, active, action);
				return;
			}

			result.handler = MENU_INPUT;
			if (action == Action::Cancel && !ReadCancelHandler(result.menu, &result.handler))
			{
				result.status = Status::GuestMemoryError;
				result.error = "active menu cancel handler is invalid or unreadable";
				return;
			}
			EECallShuttle::Request request{.function = result.handler};
			request.arguments = {
				result.menu,
				action == Action::Cancel ? 0 : static_cast<u32>(action),
				0,
				0,
			};
			if (result.source == Source::MissionGoalsLoad && action == Action::Activate)
			{
				// This runs reentrantly while NativeHostYield is observing the modal's
				// loop PC. A deferred call could mistake that original PC for its return.
				const EECallShuttle::Result call = transaction.Call(request);
				if (!AcceptCallResult(&result, call))
					return;
				result.status = Status::Success;
				return;
			}
			// Callback-registry menus run under the ordinary game scheduler. Even a
			// directional focus change can enter AVP:E's SIF-backed audio work, so
			// it must not monopolize the CPU in a synchronous shuttle call.
			if (action == Action::Activate || action == Action::Cancel)
			{
				AcceptTicket(&result, transaction.QueueDeferred(request));
				return;
			}

			const EECallShuttle::Result call = transaction.Call(request);
			if (!AcceptCallResult(&result, call))
				return;
			if (!ReadFocus(result.menu, &result.after))
				result.after = {};
			result.status = Status::Success;
		});
		return result;
	}

	Result ActivateItem(const u32 item)
	{
		Result result{.action = Action::Activate};
		EECallShuttle::RunTransaction([&result, item](EECallShuttle::Transaction&) { ActivateItemOnCPUThread(&result, item); });
		return result;
	}

	Result ApplyWhenReady(const Action action, const u32 menu_vtable, const u32 focused_item_action)
	{
		Result result{.action = action};
		if (action == Action::Cancel || !GuestObjects::IsPlausibleAddress(menu_vtable))
		{
			result.status = Status::FocusUnavailable;
			result.error = "readiness actions require a non-cancel action and a valid menu vtable";
			return result;
		}

		EECallShuttle::RunTransaction(
			[&result, action, menu_vtable, focused_item_action](EECallShuttle::Transaction&) {
				if (s_pending_ready_action.armed.load(std::memory_order_acquire))
				{
					result.status = Status::ShuttleFailure;
					result.error = "a menu readiness action is already armed";
					return;
				}

				InspectOnCPUThread(&result);
				if (result.status != Status::Success && result.status != Status::MenuUnavailable)
					return;

				const u64 id = s_pending_ready_action.next_id.fetch_add(1, std::memory_order_relaxed);
				s_pending_ready_action.menu_vtable.store(menu_vtable, std::memory_order_relaxed);
				s_pending_ready_action.focused_item_action.store(
					focused_item_action, std::memory_order_relaxed);
				s_pending_ready_action.action.store(static_cast<u8>(action), std::memory_order_relaxed);
				s_pending_ready_action.id.store(id, std::memory_order_relaxed);
				s_pending_ready_action.armed.store(true, std::memory_order_release);
				result.status = Status::Success;
				result.error = "";
				result.readiness_action_id = id;
				result.awaiting_readiness = true;
			});
		return result;
	}

	bool ShouldObserveEePc(const u32 pc)
	{
		return pc == INPUT_PROCESS && s_pending_ready_action.armed.load(std::memory_order_acquire);
	}

	void ObserveInputProcess()
	{
		if (!s_pending_ready_action.armed.load(std::memory_order_acquire))
			return;

		Result result{.action = static_cast<Action>(
						  s_pending_ready_action.action.load(std::memory_order_acquire))};
		InspectOnCPUThread(&result);

		const u32 menu_vtable = s_pending_ready_action.menu_vtable.load(std::memory_order_acquire);
		const u32 focused_item_action =
			s_pending_ready_action.focused_item_action.load(std::memory_order_acquire);
		if (result.status != Status::Success)
		{
			if (result.menu_vtable != menu_vtable)
				return;
			s_pending_ready_action.rejected_id.store(
				s_pending_ready_action.id.load(std::memory_order_acquire), std::memory_order_release);
			s_pending_ready_action.armed.store(false, std::memory_order_release);
			return;
		}
		if (result.menu_vtable != menu_vtable)
			return;
		if (!result.focused_item_action_valid || result.focused_item_action != focused_item_action)
		{
			s_pending_ready_action.rejected_id.store(
				s_pending_ready_action.id.load(std::memory_order_acquire), std::memory_order_release);
			s_pending_ready_action.armed.store(false, std::memory_order_release);
			return;
		}

		if (!NativePadReadiness::IsReady(cpuRegs.GPR.n.a0.UL[0]) ||
			AVPE::ActiveButtonInjection().inputs_mask != 0)
			return;

		AVPE::PressButtons(PhysicalInputMaskForAction(result.action), 250);
		const u64 id = s_pending_ready_action.id.load(std::memory_order_acquire);
		s_pending_ready_action.dispatched_id.store(id, std::memory_order_release);
		s_pending_ready_action.armed.store(false, std::memory_order_release);
	}

	std::string PendingActionJson()
	{
		const bool armed = s_pending_ready_action.armed.load(std::memory_order_acquire);
		const u64 id = s_pending_ready_action.id.load(std::memory_order_acquire);
		const u64 dispatched = s_pending_ready_action.dispatched_id.load(std::memory_order_acquire);
		const u64 rejected = s_pending_ready_action.rejected_id.load(std::memory_order_acquire);
		const char* state = armed ? "pending" : dispatched == id && id != 0 ? "dispatched" :
		                                    rejected == id && id != 0       ? "rejected" :
		                                                                      "none";
		return "{\"state\":\"" + std::string(state) + "\",\"id\":" + std::to_string(id) +
		       ",\"menu_vtable\":\"0x" +
		       HexWord(s_pending_ready_action.menu_vtable.load(std::memory_order_acquire)) +
		       "\",\"focused_item_action\":\"0x" +
		       HexWord(s_pending_ready_action.focused_item_action.load(std::memory_order_acquire)) +
		       "\",\"dispatched_id\":" + std::to_string(dispatched) +
		       ",\"rejected_id\":" + std::to_string(rejected) + "}";
	}

	void Reset()
	{
		s_pending_ready_action.armed.store(false, std::memory_order_release);
		s_pending_ready_action.id.store(0, std::memory_order_release);
		s_pending_ready_action.dispatched_id.store(0, std::memory_order_release);
		s_pending_ready_action.rejected_id.store(0, std::memory_order_release);
		s_pending_ready_action.menu_vtable.store(0, std::memory_order_release);
		s_pending_ready_action.focused_item_action.store(0, std::memory_order_release);
		s_pending_ready_action.action.store(static_cast<u8>(Action::Up), std::memory_order_release);
	}

	static void InspectPointerOnCPUThread(PointerResult* result)
	{
		ActiveMenu active;
		result->status = FindMenuPointer(&active, &result->error);
		result->callback_count = active.callback_count;
		result->pointer = active.object;
		result->callback = active.callback;
		result->handler = active.pointer_check;
		if (result->status != Status::Success)
			return;
		if (!ReadPointerFocus(result->pointer, &result->before))
		{
			result->status = Status::GuestMemoryError;
			result->error = "menu-capable pointer focus handle is invalid or unreadable";
			return;
		}
		result->focused_item_action_valid =
			ReadFocusedItemAction(result->before.object, &result->focused_item_action);
		if (!NativePointerMotion::ReadPosition(result->pointer, &result->observed_x, &result->observed_y))
		{
			result->status = Status::GuestMemoryError;
			result->error = "menu-capable pointer position is invalid or unreadable";
			return;
		}
		if (!NativePointerMotion::ReadPhysicalPosition(result->pointer, &result->menu_x, &result->menu_y))
		{
			result->status = Status::GuestMemoryError;
			result->error = "menu-capable pointer physical position is invalid or unreadable";
			return;
		}
	}

	PointerResult InspectPointer()
	{
		PointerResult result;
		EECallShuttle::RunTransaction(
			[&result](EECallShuttle::Transaction&) { InspectPointerOnCPUThread(&result); });
		return result;
	}

	PointerResult MovePointer(const float normalized_x, const float normalized_y)
	{
		if (!NativePointerMotion::CoordinatesAreValid(normalized_x, normalized_y))
		{
			return {
				.status = Status::InvalidCoordinates,
				.error = "normalized coordinates must be finite values in 0..1",
			};
		}

		PointerResult result;
		EECallShuttle::RunTransaction(
			[&result, normalized_x, normalized_y](EECallShuttle::Transaction& transaction) {
				InspectPointerOnCPUThread(&result);
				if (result.status != Status::Success)
					return;

				const NativePointerMotion::Result motion = NativePointerMotion::MoveAbsolute(
					transaction, result.pointer, normalized_x, normalized_y);
				result.shuttle_status = motion.shuttle_status;
				result.screen_x = motion.screen_x;
				result.screen_y = motion.screen_y;
				result.observed_x = motion.observed_x;
				result.observed_y = motion.observed_y;
				result.staging_address = motion.staging_address;
				result.return_pc = motion.return_pc;
				result.stopped_pc = motion.stopped_pc;
				result.last_avpe_text_pc = motion.last_avpe_text_pc;
				result.stack_restored = motion.stack_restored;
				result.elapsed_cycles = motion.elapsed_cycles;
				if (!motion.Succeeded())
				{
					result.status = TranslateMotionStatus(motion.status);
					result.error = motion.error;
					return;
				}

				EECallShuttle::Request check_request{.function = result.handler};
				check_request.arguments[0] = result.pointer;
				const EECallShuttle::DeferredTicket ticket = transaction.QueueDeferred(check_request);
				result.shuttle_status = ticket.status;
				result.deferred_call_id = ticket.id;
				result.deferred = ticket.Accepted();
				if (!ticket.Accepted())
				{
					result.status = ticket.status == EECallShuttle::Status::GuestMemoryError ?
					                    Status::GuestMemoryError :
					                    Status::ShuttleFailure;
					result.error = ticket.error;
					return;
				}
				result.status = Status::Success;
			});
		return result;
	}

	PointerResult MovePointerThroughDispatch(const float normalized_x, const float normalized_y)
	{
		if (!NativePointerMotion::CoordinatesAreValid(normalized_x, normalized_y))
		{
			return {
				.status = Status::InvalidCoordinates,
				.error = "normalized coordinates must be finite values in 0..1",
			};
		}

		PointerResult result;
		EECallShuttle::RunTransaction(
			[&result, normalized_x, normalized_y](EECallShuttle::Transaction& transaction) {
				InspectPointerOnCPUThread(&result);
				if (result.status != Status::Success)
					return;

				NativePointerMotion::RelativeInput relative;
				const NativePointerMotion::Result motion = NativePointerMotion::PrepareGAvPPointerRelativeInput(
					transaction, result.pointer, normalized_x, normalized_y, &relative);
				result.shuttle_status = motion.shuttle_status;
				result.screen_x = motion.screen_x;
				result.screen_y = motion.screen_y;
				result.observed_x = motion.observed_x;
				result.observed_y = motion.observed_y;
				result.elapsed_cycles = motion.elapsed_cycles;
				if (!motion.Succeeded())
				{
					result.status = TranslateMotionStatus(motion.status);
					result.error = motion.error;
					return;
				}

				const NativeInputDispatch::Result queue = NativeInputDispatch::QueuePointerMotion(
					{.pointer = result.pointer,
						.callback = result.callback,
						.x = relative.x,
						.y = relative.y});
				result.dispatch_pointer_id = queue.id;
				result.deferred = queue.Succeeded();
				if (!queue.Succeeded())
				{
					result.status = queue.status == NativeInputDispatch::Status::Busy ?
					                    Status::ShuttleFailure :
					                    Status::GuestMemoryError;
					result.error = queue.error;
					return;
				}
				result.status = Status::Success;
			});
		return result;
	}

	PointerResult ActivatePointer()
	{
		PointerResult result;
		EECallShuttle::RunTransaction([&result](EECallShuttle::Transaction& transaction) {
			InspectPointerOnCPUThread(&result);
			if (result.status != Status::Success)
				return;
			if (result.before.object == 0)
			{
				result.status = Status::FocusUnavailable;
				result.error = "menu-capable pointer is not focused on a menu item";
				return;
			}

			result.handler = MENU_POINTER_ACTION;
			EECallShuttle::Request request{.function = result.handler};
			request.arguments[0] = result.pointer;
			const EECallShuttle::DeferredTicket ticket = transaction.QueueDeferred(request);
			result.shuttle_status = ticket.status;
			result.deferred_call_id = ticket.id;
			result.deferred = ticket.Accepted();
			if (!ticket.Accepted())
			{
				result.status = ticket.status == EECallShuttle::Status::GuestMemoryError ?
				                    Status::GuestMemoryError :
				                    Status::ShuttleFailure;
				result.error = ticket.error;
				return;
			}
			result.status = Status::Success;
		});
		return result;
	}
} // namespace AVPE::NativeMenuInput
