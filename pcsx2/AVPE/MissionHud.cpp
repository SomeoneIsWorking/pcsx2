// The PC mission HUD: one bar with the minimap, the selection and the orders. Fork-local.

#include "AVPE/MissionHud.h"

#include "AVPE/InputLayout.h"
#include "AVPE/MissionHudView.h"
#include "AVPE/NativeMenuInput.h"
#include "AVPE/NativeMinimap.h"
#include "AVPE/NativeWideView.h"
#include "AVPE/NativePromptPlacement.h"
#include "AVPE/NativeUnitCommands.h"
#include "vtlb.h"

#include <lucent/log.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace AVPE
{
	namespace
	{
		constexpr float GuestWidth = 640.0f;
		constexpr float GuestHeight = 448.0f;
		// The window GMiniMap is drawn in.
		constexpr u32 MapWindow = 0;

		EECallShuttle::Request Call(const u32 function, const u32 a0, const u32 a1 = 0)
		{
			return {.function = function, .arguments = {a0, a1, 0, 0}};
		}

		bool ControllerMoved(const u32 input_device, const NativeInputCallbacks::Access& read)
		{
			constexpr int StickTravel = 0x40;
			u32 pad = 0;
			u32 buttons = 0;
			u32 sticks = 0;
			if (!read.word(input_device + MissionHud::PadOffset, &pad) || pad == 0 ||
				!read.word(pad + MissionHud::PadReportOffset, &buttons) ||
				!read.word(pad + MissionHud::PadReportOffset + 4, &sticks))
			{
				return false;
			}
			if ((buttons >> 16) != 0xFFFF && (buttons >> 16) != 0)
				return true;
			if (sticks == 0 || sticks == 0xFFFFFFFF)
				return false;
			for (int axis = 0; axis < 4; axis++)
			{
				if (std::abs(static_cast<int>((sticks >> (axis * 8)) & 0xFF) - 0x80) > StickTravel)
					return true;
			}
			return false;
		}

		bool ReadOwners(u32* const hud, u32* const pointer)
		{
			return GuestObjects::ReadWord(MissionHudModel::HudInstance, hud) && GuestObjects::IsPlausibleObject(*hud) &&
			       GuestObjects::ReadWord(MissionHudModel::PointerInstance, pointer) && GuestObjects::IsPlausibleObject(*pointer);
		}

		void Queue(EECallShuttle::Transaction& transaction, std::vector<EECallShuttle::Request> calls)
		{
			if (calls.empty())
				return;
			const EECallShuttle::DeferredTicket ticket = transaction.QueueDeferredInOrder(std::move(calls));
			if (!ticket.Accepted())
				lucent::warn("avpe-mission-hud", "the order was not sent: {}", ticket.error);
		}
	} // namespace

	MissionHud::Guest MissionHud::Guest::Live()
	{
		return {
			.read = {},
			.write = [](const u32 address, const u32 value) { return vtlb_memSafeWriteBytes(address, &value, sizeof(value)); },
		};
	}

	void MissionHud::BeginFrame(const u32 input_device, const Guest& guest)
	{
		m_stale = true;
		if (ControllerMoved(input_device, guest.read))
			InputLayout::Process().SeeController();
		PlaceMap(guest);
	}

	void MissionHud::PlaceMap(const Guest& guest)
	{
		m_map = {};
		u32 button = 0;
		if (!guest.read.word(NativeMinimap::MinimapMenuInstance, &button) || !guest.read.is_object(button))
		{
			m_map_button = 0;
			return;
		}
		std::array<u32, MapCornerWords> corners{};
		for (u32 index = 0; index < corners.size(); index++)
		{
			if (!guest.read.word(button + MapCornersOffset + index * sizeof(u32), &corners[index]))
				return;
		}
		if (button != m_map_button || corners != m_placed_corners)
		{
			m_map_button = button;
			m_original_corners = corners;
		}
		m_placed_corners = m_original_corners;
		const std::optional<DisplayRect> display = PresentedDisplay::Process().Load();
		if (display.has_value() && IsShown())
		{
			const DisplayRect room = MissionHudLayout::Make(*display, {}).map_room;
			const NativePromptPlacement::DrawOffset offset =
				NativePromptPlacement::ReadDrawOffset(MapWindow, GuestWidth, GuestHeight, GuestObjects::ReadBytes).value_or(NativePromptPlacement::DrawOffset{});
			const float x_scale = GuestWidth / (display->right - display->left);
			const float y_scale = GuestHeight / (display->bottom - display->top);
			const float narrowing = NativeWideView::Process().Narrowing();
			const auto across = [&](const float x) { return NativeWideView::ToFlat((x - display->left) * x_scale, narrowing) - offset.x; };
			const std::array<float, 4> place{across(room.left), (room.top - display->top) * y_scale - offset.y,
				across(room.right), (room.bottom - display->top) * y_scale - offset.y};
			NativeMinimap::View map;
			if (NativeMinimap::ReadView(guest.read.word, &map))
			{
				m_map = {NativeWideView::ToFrame(map.left + offset.x, narrowing) / GuestWidth, (map.top + offset.y) / GuestHeight,
					NativeWideView::ToFrame(map.left + map.width + offset.x, narrowing) / GuestWidth, (map.top + map.height + offset.y) / GuestHeight};
			}
			for (u32 index = 0; index < corners.size(); index++)
				m_placed_corners[index] = static_cast<u32>(std::lround(place[index % 4]));
		}
		for (u32 index = 0; index < corners.size(); index++)
		{
			if (corners[index] != m_placed_corners[index])
				guest.write(button + MapCornersOffset + index * sizeof(u32), m_placed_corners[index]);
		}
	}

	bool MissionHud::Replaces(const u32 node, const Guest& guest)
	{
		if (std::exchange(m_stale, false))
		{
			MissionHudModel model;
			if (!InputLayout::Process().IsController())
				model = MissionHudModel::Read(guest.read);
			model.map = m_map;
			m_replaced = std::exchange(model.replaced_nodes, {});
			std::lock_guard lock(m_mutex);
			if (model.units.empty())
				m_view.armed.reset();
			m_view.model = std::move(model);
		}
		return m_replaced.contains(node);
	}

	void MissionHud::Point(const std::optional<NormalizedPoint> point)
	{
		std::lock_guard lock(m_mutex);
		m_view.cursor = point;
	}

	MissionHud::View MissionHud::Capture() const
	{
		std::lock_guard lock(m_mutex);
		return m_view;
	}

	bool MissionHud::IsShown() const
	{
		std::lock_guard lock(m_mutex);
		return m_view.model.shown;
	}

	HudTarget MissionHud::TargetAt(const View& view) const
	{
		const std::optional<DisplayRect> display = PresentedDisplay::Process().Load();
		if (!view.model.shown || !view.cursor.has_value() || !display.has_value())
			return {};
		return MissionHudLayout::Make(*display, view.model)
		    .At(std::lerp(display->left, display->right, view.cursor->x), std::lerp(display->top, display->bottom, view.cursor->y),
				view.model);
	}

	bool MissionHud::IsUnderPointer() const
	{
		return TargetAt(Capture()).kind != HudTarget::Kind::None;
	}

	bool MissionHud::Press(const bool primary, const NativeInput::SelectionMode mode)
	{
		const View view = Capture();
		if (!view.model.shown)
			return false;
		const HudTarget target = TargetAt(view);
		if (!primary)
		{
			if (view.armed == HudCommand::Waypoints && view.places > 0 && target.kind == HudTarget::Kind::None)
			{
				SendRoute();
				return true;
			}
			return Cancel() || target.kind != HudTarget::Kind::None;
		}
		switch (target.kind)
		{
			case HudTarget::Kind::None:
				if (!view.armed.has_value())
					return false;
				Place(*view.armed, view.places == 0);
				return true;
			case HudTarget::Kind::Bar:
				return true;
			case HudTarget::Kind::Minimap:
				// The pointer's own minimap jump and drag.
				return false;
			case HudTarget::Kind::Order:
				Choose(MissionHudLayout::Commands()[target.index].command, view);
				return true;
			case HudTarget::Kind::Group:
				if (!NativeUnitCommands::Process().RecallGroup(target.index))
					lucent::info("avpe-mission-hud", "group {} not selected: an earlier command still runs", target.index + 1);
				return true;
			case HudTarget::Kind::Unit:
			{
				const MissionHudUnit& chosen = view.model.units[target.index];
				std::vector<u32> handles;
				for (const MissionHudUnit& unit : view.model.units)
				{
					const bool same = unit.handle == chosen.handle;
					if (mode == NativeInput::SelectionMode::Toggle   ? !same :
						mode == NativeInput::SelectionMode::SameType ? unit.vtable == chosen.vtable :
																	   same)
					{
						handles.push_back(unit.handle);
					}
				}
				Select(std::move(handles));
				return true;
			}
		}
		return true;
	}

	bool MissionHud::Key(const char letter)
	{
		const View view = Capture();
		const HudCommandInfo* const info = MissionHudLayout::ForKey(letter);
		if (!view.model.shown)
			return false;
		if (info != nullptr && MissionHudLayout::Offers(view.model, info->command))
			Choose(info->command, view);
		// No letter does anything else while this HUD is up.
		return true;
	}

	bool MissionHud::Cancel()
	{
		std::lock_guard lock(m_mutex);
		m_view.places = 0;
		return std::exchange(m_view.armed, std::nullopt).has_value();
	}

	void MissionHud::Choose(const HudCommand command, const View& view)
	{
		if (command == HudCommand::Special)
		{
			Cancel();
			const NativeMenuInput::Result result = NativeMenuInput::ActivateItem(view.model.special_item);
			if (!result.Succeeded())
				lucent::warn("avpe-mission-hud", "the special order was refused: {}", result.error);
			return;
		}
		if (!MissionHudLayout::Info(command).placed)
		{
			Cancel();
			Place(command, true);
			return;
		}
		if (command == HudCommand::Waypoints && view.armed == command && view.places > 0)
		{
			SendRoute();
			return;
		}
		std::lock_guard lock(m_mutex);
		m_view.armed = command;
		m_view.places = 0;
	}

	std::vector<EECallShuttle::Request> MissionHud::OrderCalls(
		const HudCommand command, const u32 hud, const u32 pointer, const bool on_enemy, const bool first_place)
	{
		const u32 place = pointer + PointerPlaceOffset;
		switch (command)
		{
			case HudCommand::Move:
				return {Call(Symbol::CommandMove__11GAvPPointerF7CVector, pointer, Symbol::NowhereVector)};
			case HudCommand::Attack:
				return {on_enemy ? Call(Symbol::CommandAttack__11GAvPPointerFb, pointer, 0) :
								   Call(Symbol::CommandAttackMove__11GAvPPointerF7CVector, pointer, Symbol::NowhereVector)};
			case HudCommand::Patrol:
				// As GCommandListMenu does with one place, when it closes.
				return {Call(Symbol::RemoveAll__19ZArray_7CVector_32_Fb, hud + PatrolOffset),
					Call(Symbol::Add__19ZArray_7CVector_32_F7CVector, hud + PatrolOffset, place),
					Call(Symbol::AddPatrolMarker__11GAvPPointerFR7CVector, pointer, place),
					Call(Symbol::AddPatrol__11GAvPPointerFP17CZArray_7CVector_, pointer, hud + PatrolOffset),
					Call(Symbol::WaypointSetDone__11GAvPPointerFv, pointer)};
			case HudCommand::Follow:
				return {Call(Symbol::CommandGuard__11GAvPPointerFv, pointer)};
			case HudCommand::Waypoints:
			{
				std::vector<EECallShuttle::Request> calls;
				if (first_place)
					calls.push_back(Call(Symbol::RemoveAll__19ZArray_7CVector_32_Fb, hud + WaypointsOffset));
				calls.push_back(Call(Symbol::Add__19ZArray_7CVector_32_F7CVector, hud + WaypointsOffset, place));
				calls.push_back(Call(Symbol::AddWaypointMarker__11GAvPPointerF7CVector, pointer, place));
				return calls;
			}
			case HudCommand::Aggressive:
			case HudCommand::Defensive:
			case HudCommand::StandGround:
			case HudCommand::NoAttack:
				return {Call(Symbol::CommandChangeAttitude__11GAvPPointerFQ25GUnit19AttitudeSettingEnum, pointer,
					static_cast<u32>(command) - static_cast<u32>(HudCommand::Aggressive))};
			case HudCommand::Special:
				break;
		}
		return {};
	}

	std::vector<EECallShuttle::Request> MissionHud::SelectCalls(
		const std::vector<u32>& handles, const u32 hud, const u32 pointer, const u32 deselect, const u32 add_select)
	{
		std::vector<EECallShuttle::Request> calls{Call(deselect, pointer)};
		for (const u32 handle : handles)
			calls.push_back(Call(add_select, pointer, handle));
		// As after a selection with the pointer: the menu that fits the units.
		calls.push_back(Call(Symbol::Refresh__11GInGameMenuFv, hud));
		return calls;
	}

	void MissionHud::Place(const HudCommand command, const bool first_place)
	{
		EECallShuttle::RunTransaction([command, first_place](EECallShuttle::Transaction& transaction) {
			u32 hud = 0;
			u32 pointer = 0;
			if (!ReadOwners(&hud, &pointer))
				return;
			const bool on_enemy = NativeUnitCommands::IsOnEnemy({});
			Queue(transaction, OrderCalls(command, hud, pointer, on_enemy, first_place));
		});
		std::lock_guard lock(m_mutex);
		if (command == HudCommand::Waypoints)
			m_view.places++;
		else
			m_view.armed.reset();
	}

	void MissionHud::SendRoute()
	{
		Cancel();
		EECallShuttle::RunTransaction([](EECallShuttle::Transaction& transaction) {
			u32 hud = 0;
			u32 pointer = 0;
			if (ReadOwners(&hud, &pointer))
				Queue(transaction, {Call(Symbol::CommandMove__11GAvPPointerFP17CZArray_7CVector_, pointer, hud + WaypointsOffset)});
		});
	}

	void MissionHud::Select(std::vector<u32> handles)
	{
		Cancel();
		EECallShuttle::RunTransaction([&handles](EECallShuttle::Transaction& transaction) {
			u32 hud = 0;
			u32 pointer = 0;
			u32 vtable = 0;
			u32 deselect = 0;
			u32 add_select = 0;
			if (ReadOwners(&hud, &pointer) && GuestObjects::ReadWord(pointer, &vtable) &&
				GuestObjects::ReadWord(vtable + DeselectVirtual, &deselect) &&
				GuestObjects::ReadWord(vtable + AddSelectVirtual, &add_select))
			{
				Queue(transaction, SelectCalls(handles, hud, pointer, deselect, add_select));
			}
		});
	}

	void MissionHud::Render(const DisplayRect& display) const
	{
		const View view = Capture();
		if (!view.model.shown)
			return;
		MissionHudView::State state{.cursor = view.cursor, .armed = view.armed};
		if (state.cursor.has_value())
		{
			state.cursor = NormalizedPoint{std::lerp(display.left, display.right, view.cursor->x),
				std::lerp(display.top, display.bottom, view.cursor->y)};
		}
		if (view.model.drag.has_value())
		{
			const DisplayRect& drag = *view.model.drag;
			state.drag = DisplayRect{std::lerp(display.left, display.right, drag.left), std::lerp(display.top, display.bottom, drag.top),
				std::lerp(display.left, display.right, drag.right), std::lerp(display.top, display.bottom, drag.bottom)};
		}
		MissionHudView::Render(MissionHudLayout::Make(display, view.model), view.model, state);
	}

	void MissionHud::Reset()
	{
		m_stale = true;
		m_replaced.clear();
		m_map_button = 0;
		std::lock_guard lock(m_mutex);
		m_view = {};
	}

	MissionHud& MissionHud::Process()
	{
		static MissionHud s_process_hud;
		return s_process_hud;
	}
} // namespace AVPE
