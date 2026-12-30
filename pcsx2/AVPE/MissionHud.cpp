// The PC mission HUD: one bar with the minimap, the selection and the orders. Fork-local.

#include "AVPE/MissionHud.h"

#include "AVPE/GameCursor.h"
#include "AVPE/InputLayout.h"
#include "AVPE/KeyBindings.h"
#include "AVPE/MissionHudTheme.h"
#include "AVPE/MissionHudView.h"
#include "AVPE/MissionPortraits.h"
#include "AVPE/MissionRecords.h"
#include "AVPE/MissionSelection.h"
#include "AVPE/NativeMenuInput.h"
#include "AVPE/NativeMinimap.h"
#include "AVPE/NativeWideView.h"
#include "AVPE/NativePromptPlacement.h"
#include "AVPE/NativeUnitCommands.h"
#include "GS/Renderers/Common/GSTexture.h"
#include "vtlb.h"

#include <lucent/log.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace AVPE
{
	namespace
	{
		using EECallShuttle::CallOf;
		constexpr float GuestWidth = 640.0f;
		constexpr float GuestHeight = 448.0f;
		// The window GMiniMap is drawn in.
		constexpr u32 MapWindow = 0;
		constexpr u32 HumanPlayer = 1;

		// The callee's second argument points at these bytes.
		template <typename T>
		EECallShuttle::Request CallWith(const u32 function, const u32 a0, const T& data)
		{
			EECallShuttle::Request request = CallOf(function, a0);
			request.buffer.resize(sizeof(data));
			std::memcpy(request.buffer.data(), &data, sizeof(data));
			request.buffer_argument = 1;
			return request;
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
			// The window has a cursor of its own, in a pause and an intro too.
			if (u32 pointer = 0; !InputLayout::Process().IsController() && guest.read.word(MissionHudModel::PointerInstance, &pointer) && pointer != 0)
				m_replaced.insert(pointer + MissionHudModel::PointerSpriteNode);
			std::lock_guard lock(m_mutex);
			if (model.units.empty())
				m_view.armed.reset();
			// Another selection wants its own orders.
			const bool selected_anew = std::ranges::any_of(model.units, [this](const MissionHudUnit& unit) {
				return std::ranges::find(m_view.model.units, unit.handle, &MissionHudUnit::handle) == m_view.model.units.end();
			});
			if (selected_anew || !MissionHudShop::Offered(model))
				m_view.shop = {};
			m_view.shop.Follow(model);
			m_view.model = std::move(model);
			MissionRecords::Process().Step({guest.read, guest.write},
				m_view.model.shown && !m_view.shop.open && TargetAt(m_view).kind == HudTarget::Kind::Order);
			StepPortraits();
		}
		return m_replaced.contains(node);
	}

	void MissionHud::StepPortraits() const
	{
		std::vector<MissionPortraits::Subject> subjects;
		subjects.reserve(m_view.shop.chosen.size() + m_view.shop.items.size() + m_view.model.units.size());
		for (const u32 item : m_view.shop.chosen)
			subjects.push_back({.model = m_view.shop.items[item].Model()});
		for (const MissionHudShop::Item& item : m_view.shop.items)
		{
			if (item.good.IsUnit())
				subjects.push_back({.model = item.Model()});
		}
		for (const MissionHudUnit& unit : m_view.model.units)
			subjects.push_back({unit.model, unit.object});
		MissionPortraits::Subject filmed;
		if (m_view.model.units.size() == 1 && !m_view.shop.open)
			filmed = subjects.back();
		const ImU32 background = MissionHudTheme::Of(m_view.model.faction).ground;
		// A layer is cleared to a quarter of what it is told.
		const auto part = [background](const int shift) { return 4.0f * static_cast<float>((background >> shift) & 0xFF); };
		MissionPortraits::Process().Step(MissionPortraits::Guest::Live(), m_view.model.shown, subjects, filmed,
			{part(IM_COL32_R_SHIFT), part(IM_COL32_G_SHIFT), part(IM_COL32_B_SHIFT)});
	}

	void MissionHud::Point(const std::optional<NormalizedPoint> point)
	{
		std::lock_guard lock(m_mutex);
		m_view.cursor = point;
	}

	void MissionHud::SeeHand(const std::optional<NormalizedPoint> point, const bool selects)
	{
		std::lock_guard lock(m_mutex);
		m_view.hand = point;
		if (selects)
			m_view.selects_to = point;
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
		return MissionHudLayout::Make(*display, view.model, view.shop)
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
		const bool on_map = target.kind == HudTarget::Kind::Minimap;
		if (primary && target.kind != HudTarget::Kind::None)
		{
			std::lock_guard lock(m_mutex);
			m_view.held = target;
		}
		if (!primary)
		{
			const bool on_place = on_map || target.kind == HudTarget::Kind::None;
			if (mode == NativeInput::SelectionMode::Toggle && on_place && !view.shop.open && !view.model.units.empty() &&
				(!view.armed.has_value() || view.shift_route))
			{
				AddToShiftRoute(view, on_map);
				return true;
			}
			if (view.armed == HudCommand::Waypoints && view.places > 0 && on_place)
			{
				SendRoute();
				return true;
			}
			if (view.armed == HudCommand::Gather && view.places > 0 && on_place)
			{
				SendGathering(view.places);
				return true;
			}
			if (view.shop.open)
			{
				// The world still takes its right click.
				ActInShop(target, false, view);
				return target.kind != HudTarget::Kind::None;
			}
			if (Cancel())
				return true;
			if (on_map && !view.model.units.empty())
				Place(HudCommand::Move, true, true);
			return target.kind != HudTarget::Kind::None;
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
				// The pointer's own minimap jump and drag, unless an order waits for its place.
				if (!view.armed.has_value() || view.armed == HudCommand::Follow)
					return false;
				Place(*view.armed, view.places == 0, true);
				return true;
			case HudTarget::Kind::Order:
				Choose(MissionHudLayout::Commands()[target.index].command, view);
				return true;
			case HudTarget::Kind::Group:
				if (!NativeUnitCommands::Process().RecallGroup(target.index))
					lucent::info("avpe-mission-hud", "group {} not selected: an earlier command still runs", target.index + 1);
				return true;
			case HudTarget::Kind::Offer:
			case HudTarget::Kind::Upgrade:
			case HudTarget::Kind::Chosen:
			case HudTarget::Kind::Send:
			case HudTarget::Kind::Close:
				ActInShop(target, true, view);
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
				Select(handles);
				return true;
			}
		}
		return true;
	}

	void MissionHud::Release()
	{
		std::lock_guard lock(m_mutex);
		m_view.held = {};
	}

	bool MissionHud::Key(const u32 key, const bool shift)
	{
		const View view = Capture();
		if (!view.model.shown)
			return false;
		const bool letter = key >= 'A' && key <= 'Z';
		if (view.shop.open)
		{
			if (!letter)
				return false;
			// Only which cell holds what matters, so any window does.
			constexpr DisplayRect AnyWindow{0.0f, 0.0f, 1280.0f, 720.0f};
			ActInShop(MissionHudLayout::Make(AnyWindow, view.model, view.shop).ForShopKey(static_cast<char>(key), shift), true, view);
			return true;
		}
		const std::optional<GameKey> action = KeyBindings::Process().ActionOf(key);
		// The camera's keys and the like are not the bar's.
		if (action.has_value() && !KeyBindings::OrderOf(*action).has_value())
			return false;
		if (action.has_value() && MissionHudLayout::Offers(view.model, *KeyBindings::OrderOf(*action)))
			Choose(*KeyBindings::OrderOf(*action), view);
		// No letter does anything else while this HUD is up.
		return action.has_value() || letter;
	}

	bool MissionHud::Order(const HudCommand command)
	{
		const View view = Capture();
		if (!view.model.shown || view.shop.open || !MissionHudLayout::Offers(view.model, command))
			return false;
		Choose(command, view);
		return true;
	}

	bool MissionHud::AddToGroup(const u32 group) const
	{
		const View view = Capture();
		if (!view.model.shown)
			return false;
		std::vector<u32> selected;
		selected.reserve(view.model.units.size());
		for (const MissionHudUnit& unit : view.model.units)
			selected.push_back(unit.handle);
		MissionSelection::AddToGroup(selected, group);
		return true;
	}

	bool MissionHud::SelectOnScreen()
	{
		const View view = Capture();
		const std::optional<DisplayRect> display = PresentedDisplay::Process().Load();
		if (!view.model.shown || !display.has_value())
			return false;
		Cancel();
		const float bar = MissionHudLayout::Make(*display, view.model, view.shop).bar.top;
		MissionSelection::SelectOnScreen((bar - display->top) / (display->bottom - display->top));
		return true;
	}

	bool MissionHud::SelectArmy()
	{
		if (!Capture().model.shown)
			return false;
		Cancel();
		MissionSelection::SelectArmy();
		return true;
	}

	bool MissionHud::Cancel()
	{
		std::lock_guard lock(m_mutex);
		m_view.places = 0;
		m_view.shift_route = false;
		const bool was_open = std::exchange(m_view.shop, {}).open;
		return std::exchange(m_view.armed, std::nullopt).has_value() || was_open;
	}

	bool MissionHud::Confirm()
	{
		const View view = Capture();
		if (!view.model.shown || !view.shop.open)
			return false;
		ActInShop({HudTarget::Kind::Send, 0}, true, view);
		return true;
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
		if (command == HudCommand::ShiftedSpecial)
		{
			Cancel();
			if (!NativeUnitCommands::Process().UseShiftedSpecial())
				lucent::info("avpe-mission-hud", "a unit command is still running");
			return;
		}
		if (command == HudCommand::Reinforce)
		{
			Cancel();
			OpenShop(view.model);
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
		const HudCommand command, const u32 hud, const u32 pointer, const bool on_enemy, const bool first_place,
		const std::optional<Place3>& elsewhere)
	{
		// The move orders look up the pointer's place themselves when they are given nowhere.
		const auto at_place = [&](const u32 function, const u32 object, const u32 here) {
			return elsewhere.has_value() ? CallWith(function, object, *elsewhere) : CallOf(function, object, here);
		};
		const u32 place = pointer + PointerPlaceOffset;
		switch (command)
		{
			case HudCommand::Move:
				return {at_place(Symbol::CommandMove__11GAvPPointerF7CVector, pointer, Symbol::NowhereVector)};
			case HudCommand::Attack:
				return {on_enemy && !elsewhere.has_value() ? CallOf(Symbol::CommandAttack__11GAvPPointerFb, pointer, 0) :
															 at_place(Symbol::CommandAttackMove__11GAvPPointerF7CVector, pointer, Symbol::NowhereVector)};
			case HudCommand::Patrol:
				// As GCommandListMenu does with one place, when it closes.
				return {CallOf(Symbol::RemoveAll__19ZArray_7CVector_32_Fb, hud + PatrolOffset),
					at_place(Symbol::Add__19ZArray_7CVector_32_F7CVector, hud + PatrolOffset, place),
					at_place(Symbol::AddPatrolMarker__11GAvPPointerFR7CVector, pointer, place),
					CallOf(Symbol::AddPatrol__11GAvPPointerFP17CZArray_7CVector_, pointer, hud + PatrolOffset),
					CallOf(Symbol::WaypointSetDone__11GAvPPointerFv, pointer)};
			case HudCommand::Follow:
				return {CallOf(Symbol::CommandGuard__11GAvPPointerFv, pointer)};
			case HudCommand::Waypoints:
			{
				std::vector<EECallShuttle::Request> calls;
				if (first_place)
					calls.push_back(CallOf(Symbol::RemoveAll__19ZArray_7CVector_32_Fb, hud + WaypointsOffset));
				calls.push_back(at_place(Symbol::Add__19ZArray_7CVector_32_F7CVector, hud + WaypointsOffset, place));
				calls.push_back(at_place(Symbol::AddWaypointMarker__11GAvPPointerF7CVector, pointer, place));
				return calls;
			}
			case HudCommand::Gather:
			{
				std::vector<EECallShuttle::Request> calls;
				if (first_place)
					calls.push_back(CallOf(Symbol::RemoveAll__19ZArray_7CVector_32_Fb, hud + GatherOffset));
				calls.push_back(at_place(Symbol::Add__19ZArray_7CVector_32_F7CVector, hud + GatherOffset, place));
				calls.push_back(at_place(Symbol::AddGatherMarker__11GAvPPointerF7CVector, pointer, place));
				return calls;
			}
			case HudCommand::Aggressive:
			case HudCommand::Defensive:
			case HudCommand::StandGround:
			case HudCommand::NoAttack:
				return {CallOf(Symbol::CommandChangeAttitude__11GAvPPointerFQ25GUnit19AttitudeSettingEnum, pointer,
					static_cast<u32>(command) - static_cast<u32>(HudCommand::Aggressive))};
			case HudCommand::Stop:
				return {CallWith(Symbol::OnReceiveMessage__11GAvPPointerFP8CMessage, pointer, StopMessage)};
			case HudCommand::Special:
			case HudCommand::ShiftedSpecial:
			case HudCommand::Reinforce:
				break;
		}
		return {};
	}

	void MissionHud::AddToShiftRoute(const View& view, const bool on_map)
	{
		{
			std::lock_guard lock(m_mutex);
			m_view.armed = HudCommand::Waypoints;
			m_view.shift_route = true;
		}
		Place(HudCommand::Waypoints, view.places == 0, on_map);
	}

	void MissionHud::EndRoute()
	{
		const View view = Capture();
		if (view.shift_route && view.places > 0)
			SendRoute();
	}

	void MissionHud::Place(const HudCommand command, const bool first_place, const bool on_map)
	{
		EECallShuttle::RunTransaction([command, first_place, on_map](EECallShuttle::Transaction& transaction) {
			u32 hud = 0;
			u32 pointer = 0;
			if (!ReadOwners(&hud, &pointer))
				return;
			const bool on_enemy = NativeUnitCommands::IsOnEnemy({});
			std::optional<Place3> elsewhere;
			if (on_map)
			{
				const std::optional<NativeMinimap::WorldPoint> point = NativeMinimap::WorldUnderPointer(pointer);
				if (!point.has_value())
					return;
				elsewhere = {point->x, point->y, 0.0f};
				u32 world = 0;
				u32 camera = 0;
				u32 viewport = 0;
				GuestObjects::ReadWord(MissionHudModel::WorldInstance, &world);
				if (GuestObjects::ReadWord(Symbol::pThe__10GAvPCamera, &camera) && GuestObjects::IsPlausibleObject(camera))
					GuestObjects::ReadWord(camera + ViewportOffset, &viewport);
				EECallShuttle::Request height = CallOf(Symbol::GetHeight__8GfsWorldFsR7CVector, world, viewport & 0xFFFF);
				height.buffer.resize(sizeof(*elsewhere));
				std::memcpy(height.buffer.data(), elsewhere->data(), sizeof(*elsewhere));
				height.buffer_argument = 2;
				const EECallShuttle::Result ground = transaction.Call(height);
				if (ground.Succeeded())
					(*elsewhere)[2] = ground.f0;
			}
			Queue(transaction, OrderCalls(command, hud, pointer, on_enemy, first_place, elsewhere));
		});
		std::unique_lock lock(m_mutex);
		if (command == HudCommand::Waypoints)
		{
			m_view.places++;
		}
		else if (command == HudCommand::Gather)
		{
			const u32 places = ++m_view.places;
			// Aliens carry what they find, Predators keep it.
			const u32 most = m_view.model.faction == HudFaction::Aliens ? 2 : 1;
			lock.unlock();
			if (places >= most)
				SendGathering(places);
		}
		else
		{
			m_view.armed.reset();
		}
	}

	void MissionHud::SendGathering(const u32 places)
	{
		Cancel();
		std::lock_guard lock(m_mutex);
		m_view.gathering = places;
	}

	void MissionHud::Tick()
	{
		const View view = Capture();
		if (view.gathering == 0)
			return;
		bool sent = !view.model.shown;
		if (!sent)
		{
			EECallShuttle::RunTransaction([&sent, &view](EECallShuttle::Transaction& transaction) {
				u32 hud = 0;
				u32 pointer = 0;
				u32 places = 0;
				u32 count = 0;
				std::array<Place3, 2> place{};
				const bool two = view.gathering == place.size();
				if (!ReadOwners(&hud, &pointer) || !GuestObjects::ReadWord(hud + GatherOffset, &places) ||
					!GuestObjects::ReadWord(hud + GatherOffset + sizeof(u32), &count) || count != view.gathering ||
					!GuestObjects::ReadBytes(places, place.data(), view.gathering * sizeof(Place3)))
				{
					return;
				}
				if (!two && view.model.faction == HudFaction::Predators)
					GuestObjects::ReadBytes(Symbol::NowhereVector, &place[1], sizeof(place[1]));
				if (!transaction.QueueDeferredInOrder({GatherCall(pointer, place[0], place[1])}).Accepted())
					return;
				MissionRecords::GatherSent(MissionRecords::Guest::Live(), place[0], two ? std::optional(place[1]) : std::nullopt);
				sent = true;
			});
		}
		if (sent)
		{
			std::lock_guard lock(m_mutex);
			m_view.gathering = 0;
		}
	}

	EECallShuttle::Request MissionHud::GatherCall(const u32 pointer, const Place3& from, const Place3& to)
	{
		std::array<u32, 10> message{};
		std::ranges::copy(GatherMessage, message.begin());
		std::ranges::transform(from, message.begin() + 3, [](const float axis) { return std::bit_cast<u32>(axis); });
		message[6] = std::bit_cast<u32>(GatherReach);
		std::ranges::transform(to, message.begin() + 7, [](const float axis) { return std::bit_cast<u32>(axis); });
		return CallWith(Symbol::OnReceiveMessage__11GAvPPointerFP8CMessage, pointer, message);
	}

	void MissionHud::SendRoute()
	{
		Cancel();
		EECallShuttle::RunTransaction([](EECallShuttle::Transaction& transaction) {
			u32 hud = 0;
			u32 pointer = 0;
			if (ReadOwners(&hud, &pointer))
			{
				Queue(transaction, {CallOf(Symbol::CommandMove__11GAvPPointerFP17CZArray_7CVector_, pointer, hud + WaypointsOffset)});
				u32 places = 0;
				if (GuestObjects::ReadWord(hud + WaypointsOffset + sizeof(u32), &places))
					MissionRecords::RouteSent(MissionRecords::Guest::Live(), places);
			}
		});
	}

	void MissionHud::Select(const std::vector<u32>& handles)
	{
		Cancel();
		MissionSelection::Select(handles);
	}

	EECallShuttle::Request MissionHud::PurchaseCall(const u32 cost, const u32 supply, const u32 base)
	{
		return {.function = Symbol::SendGoods__24GMarineOrderingInterfaceFiiiP5GUnit, .arguments = {HumanPlayer, cost, supply, base}};
	}

	std::vector<EECallShuttle::Request> MissionHud::UpgradeCalls(
		const std::vector<EECallShuttle::Request>& units, const bool vision, const u32 id, const u32 cost, const u32 player)
	{
		std::vector<EECallShuttle::Request> calls = units;
		calls.insert(vision ? calls.begin() : calls.end(), CallOf(Symbol::Upgrade__10GxTechTreeFUib, id, HumanPlayer));
		calls.push_back({.function = Symbol::DecResources__14GPlayerManagerFf, .arguments = {player}, .float_argument = static_cast<float>(cost)});
		return calls;
	}

	void MissionHud::OpenShop(const MissionHudModel& model)
	{
		MissionHudShop shop{.open = true, .upgrades_only = model.faction == HudFaction::Aliens};
		EECallShuttle::RunTransaction([&shop, &model](EECallShuttle::Transaction& transaction) {
			const auto price = [&transaction](const u32 function, const u32 name, u32* const value) {
				const EECallShuttle::Result result = transaction.Call(CallOf(function, name));
				*value = static_cast<u32>(result.v0);
				if (!result.Succeeded())
					lucent::warn("avpe-mission-hud", "no price for class {:08x}: {}", name, result.error);
				return result.Succeeded();
			};
			for (MissionHudGood& good : MissionHudGoods::Read({}, model.base))
			{
				if (!MissionHudShop::IsEnabled(model, good.id) || (shop.upgrades_only && good.upgrade_name.empty()))
					continue;
				MissionHudShop::Item item{.upgrade_cost = good.upgrade_cost};
				if ((!good.IsUnit() || (price(Symbol::GetCost__24GMarineOrderingInterfaceFUi, good.id, &item.cost) &&
										   price(Symbol::GetSupply__24GMarineOrderingInterfaceFUi, good.id, &item.supply))) &&
					(item.upgrade_cost != 0 || price(Symbol::GetUpgradeCost__24GMarineOrderingInterfaceFUi, good.id, &item.upgrade_cost)))
				{
					item.good = std::move(good);
					shop.items.push_back(std::move(item));
				}
			}
			shop.Follow(model);
		});
		if (shop.items.empty())
			return;
		EECallShuttle::RunTransaction([](EECallShuttle::Transaction&) { MissionRecords::ShopOpened(MissionRecords::Guest::Live()); });
		std::lock_guard lock(m_mutex);
		m_view.shop = std::move(shop);
	}

	void MissionHud::ActInShop(const HudTarget target, const bool add, const View& view)
	{
		using Refusal = MissionHudShop::Refusal;
		const auto drop = [this](const auto place) {
			std::lock_guard lock(m_mutex);
			if (static_cast<size_t>(place) < m_view.shop.chosen.size())
				m_view.shop.chosen.erase(m_view.shop.chosen.begin() + place);
		};
		switch (target.kind)
		{
			case HudTarget::Kind::Offer:
				if (!add)
				{
					const auto last = std::ranges::find(view.shop.chosen.rbegin(), view.shop.chosen.rend(), target.index);
					if (last != view.shop.chosen.rend())
						drop(std::distance(last, view.shop.chosen.rend()) - 1);
				}
				else if (view.shop.CanChoose(view.model, target.index) == Refusal::None)
				{
					std::lock_guard lock(m_mutex);
					if (m_view.shop.open)
						m_view.shop.chosen.push_back(target.index);
				}
				return;
			case HudTarget::Kind::Chosen:
				drop(target.index);
				return;
			case HudTarget::Kind::Upgrade:
				if (add && view.shop.CanUpgrade(view.model, target.index) == Refusal::None)
				{
					Upgrade(view.shop.items[target.index]);
					std::lock_guard lock(m_mutex);
					if (m_view.shop.open)
						m_view.shop.items[target.index].upgraded = true;
				}
				return;
			case HudTarget::Kind::Send:
				if (add && view.shop.CanSend(view.model) == Refusal::None)
				{
					Purchase(view);
					Cancel();
				}
				return;
			case HudTarget::Kind::Close:
				Cancel();
				return;
			default:
				return;
		}
	}

	void MissionHud::Purchase(const View& view)
	{
		EECallShuttle::RunTransaction([&view](EECallShuttle::Transaction& transaction) {
			constexpr u32 Places = Symbol::SelectedCRC__24GMarineOrderingInterface_size / sizeof(u32);
			static_assert(MissionHudShop::MostUnits <= Places);
			const Guest guest = Guest::Live();
			for (u32 place = 0; place < Places; place++)
			{
				const u32 name = place < view.shop.chosen.size() ? view.shop.items[view.shop.chosen[place]].good.id : 0;
				if (!guest.write(Symbol::SelectedCRC__24GMarineOrderingInterface + place * sizeof(u32), name))
				{
					lucent::warn("avpe-mission-hud", "the units to order were not written");
					return;
				}
			}
			Queue(transaction, {PurchaseCall(view.shop.Cost(), view.shop.Supply(), view.model.base)});
		});
	}

	void MissionHud::Upgrade(const MissionHudShop::Item& item)
	{
		EECallShuttle::RunTransaction([&item](EECallShuttle::Transaction& transaction) {
			u32 world = 0;
			u32 player = 0;
			u32 node = 0;
			if (!GuestObjects::ReadWord(MissionHudModel::WorldInstance, &world) || !GuestObjects::IsPlausibleObject(world) ||
				!GuestObjects::ReadWord(world + MissionHudModel::PlayerOffset, &player) || !GuestObjects::IsPlausibleObject(player) ||
				!GuestObjects::ReadWord(player + MissionSelection::UnitsOffset, &node))
			{
				return;
			}
			std::vector<EECallShuttle::Request> units;
			for (u32 seen = 0; node != 0 && seen < MissionHudModel::MaxItems; seen++)
			{
				u32 unit = 0;
				u32 next = 0;
				u32 vtable = 0;
				u32 is_derived = 0;
				u32 upgrade = 0;
				u32 vision = 0;
				u32 marks = 0;
				u32 other_marks = 0;
				if (!GuestObjects::ReadWord(node + MissionSelection::EntryUnitOffset, &unit) || !GuestObjects::ReadWord(node + MissionSelection::EntryNextOffset, &next) ||
					!GuestObjects::IsPlausibleObject(unit) || !GuestObjects::ReadWord(unit, &vtable) ||
					!GuestObjects::ReadWord(vtable + IsDerivedVirtual, &is_derived) ||
					!GuestObjects::ReadWord(vtable + UpgradeVirtual, &upgrade) ||
					!GuestObjects::ReadWord(unit + VisionOffset, &vision) ||
					!GuestObjects::ReadWord(unit + UpgradeMarksOffset, &marks) ||
					!GuestObjects::ReadWord(unit + UpgradeMarksOffset + 4, &other_marks))
				{
					break;
				}
				node = next;
				if (!item.good.IsUnit())
				{
					if (vision != 0)
						units.push_back(CallOf(Symbol::CalcVisionModeRadii__5GUnitFv, unit));
					continue;
				}
				// Bytes +0x26A and +0x26D.
				const bool excluded = (marks & 0x00FF'0000) != 0 || (other_marks & 0x0000'FF00) != 0;
				if (!excluded && (transaction.Call(CallOf(is_derived, unit, item.good.id)).v0 & 0xFF) != 0)
					units.push_back(CallOf(upgrade, unit));
			}
			Queue(transaction, UpgradeCalls(units, !item.good.IsUnit(), item.good.id, item.upgrade_cost, player));
		});
	}

	void MissionHud::Render(const DisplayRect& display) const
	{
		const View view = Capture();
		if (!view.model.shown)
		{
			GameCursor::Process().Show(std::nullopt, {});
			return;
		}
		MissionHudView::State state{.cursor = view.hand, .armed = view.armed, .held = view.held};
		state.portrait = [](const u32 model, const u32 unit) {
			const GSTexture* const picture = MissionPortraits::Process().Find({model, unit});
			return picture == nullptr ? ImTextureID_Invalid : reinterpret_cast<ImTextureID>(picture->GetNativeHandle());
		};
		if (state.cursor.has_value())
		{
			state.cursor = NormalizedPoint{std::lerp(display.left, display.right, view.hand->x),
				std::lerp(display.top, display.bottom, view.hand->y)};
		}
		if (view.model.drag.has_value())
		{
			DisplayRect drag = *view.model.drag;
			// The game's own box ends where the cursor was some frames ago.
			if (const std::optional<NormalizedPoint>& to = view.selects_to; to.has_value() && view.model.drag_from.has_value())
			{
				const NormalizedPoint& from = *view.model.drag_from;
				drag = {std::min(from.x, to->x), std::min(from.y, to->y), std::max(from.x, to->x), std::max(from.y, to->y)};
			}
			state.drag = DisplayRect{std::lerp(display.left, display.right, drag.left), std::lerp(display.top, display.bottom, drag.top),
				std::lerp(display.left, display.right, drag.right), std::lerp(display.top, display.bottom, drag.bottom)};
		}
		MissionHudView::Render(MissionHudLayout::Make(display, view.model, view.shop), view.model, view.shop, state);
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
