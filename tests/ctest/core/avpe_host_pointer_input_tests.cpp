#include "pcsx2-avpe/HostPointerInput.h"

#include <gtest/gtest.h>

#include <optional>
#include <utility>
#include <vector>

namespace
{
	using AVPE::HostPointerInput;
	using AVPE::NativeInput::ButtonEdge;
	using AVPE::NativeInput::MouseButton;
	namespace NativeMenuInput = AVPE::NativeMenuInput;
	namespace NativeInput = AVPE::NativeInput;
	namespace NativeCameraInput = AVPE::NativeCameraInput;
	namespace NativeItemPointer = AVPE::NativeItemPointer;

	using AVPE::NativeInput::SelectionMode;
	constexpr SelectionMode Replace = SelectionMode::Replace;

	struct Edge
	{
		MouseButton button;
		ButtonEdge edge;
		SelectionMode selection = SelectionMode::Replace;
		bool operator==(const Edge&) const = default;
	};

	class HostPointerInputTest : public testing::Test
	{
	protected:
		bool menu_open = false;
		bool mission = true;
		NativeMenuInput::Source menu_source = NativeMenuInput::Source::CallbackRegistry;
		u32 menu_vtable = 0;
		bool item_has_focus = true;
		bool on_minimap = false;
		int jumps = 0;
		float zoomed = 0.0f;
		std::vector<std::pair<float, float>> turns;
		int straightened = 0;
		bool on_prompt = false;
		bool on_item = false;
		// The guest gives a pointed item the focus a little later.
		bool focused = true;
		int hud_clicks = 0;
		bool on_hud = false;
		bool in_window = false;
		bool controls_take_presses = false;
		std::optional<AVPE::NormalizedPoint> hud_point;
		std::vector<std::pair<bool, SelectionMode>> hud_presses;
		int prompt_activations = 0;
		std::vector<NativeMenuInput::Action> menu_actions;
		std::vector<Edge> edges;
		std::vector<std::pair<float, float>> pointer_moves;
		std::pair<float, float> scroll;
		static constexpr std::pair Still{0.0f, 0.0f};
		HostPointerInput input{Guest()};

		HostPointerInput::Guest Guest()
		{
			return {
				.inspect_menu = [this] {
					NativeMenuInput::Result result;
					result.status = menu_open ? NativeMenuInput::Status::Success : NativeMenuInput::Status::MenuUnavailable;
					result.source = menu_source;
					result.menu_vtable = menu_vtable;
					result.menu = 0x01234560;
					result.before.object = item_has_focus ? 0x01300000 : 0;
					return result; },
				.menu_action = [this](const NativeMenuInput::Action action) {
					menu_actions.push_back(action);
					return Succeeded<NativeMenuInput::Result>(); },
				.activate_prompt = [this](float, float) {
					prompt_activations += on_prompt ? 1 : 0;
					return on_prompt; },
				.point_item = [this](u32, float, float) { return Item(); },
				.click_hud = [this](float, float) {
					hud_clicks += on_item ? 1 : 0;
					return Item(); },
				.point_controls = [](AVPE::NormalizedPoint) {},
				.press_controls = [this](AVPE::NormalizedPoint) { return controls_take_presses; },
				.point_mission_hud = [this](const std::optional<AVPE::NormalizedPoint> point) { hud_point = point; },
				.press_mission_hud = [this](const bool primary, const SelectionMode mode) {
					if (on_hud)
						hud_presses.emplace_back(primary, mode);
					return on_hud; },
				.release_mission_hud = [] {},
				.on_mission_hud = [this] { return on_hud; },
				.in_window = [this] { return in_window; },
				.move_pointer = [this](const float x, const float y) {
					pointer_moves.emplace_back(x, y);
					NativeInput::Result result;
					result.status = mission ? NativeInput::Status::Success : NativeInput::Status::PointerUnavailable;
					return result; },
				.button_edge = [this](const MouseButton button, const ButtonEdge edge, const SelectionMode selection) {
					edges.push_back({button, edge, selection});
					NativeInput::ButtonResult result;
					result.status = mission ? NativeInput::Status::Success : NativeInput::Status::PointerUnavailable;
					return result; },
				.camera = [this](const NativeCameraInput::Action action, float, float) {
					NativeCameraInput::Result result;
					result.status = NativeCameraInput::Status::Success;
					if (action == NativeCameraInput::Action::Jump)
					{
						jumps += on_minimap ? 1 : 0;
						result.status = on_minimap ? NativeCameraInput::Status::Success : NativeCameraInput::Status::OffMinimap;
					}
					return result; },
				.scroll = [this](const float right, const float down) { scroll = {right, down}; },
				.zoom = [this](const float steps) { zoomed += steps; },
				.turn = [this](const float left, const float up) { turns.emplace_back(left, up); },
				.straighten = [this] { straightened++; },
			};
		}

		void WaitForContext()
		{
			for (int tick = 0; tick < HostPointerInput::ContextTicks; tick++)
				input.Tick();
		}

		NativeItemPointer::Result Item() const
		{
			return on_item ? NativeItemPointer::Result{NativeItemPointer::Status::Success, 0x01300000, focused} :
			                 NativeItemPointer::Result{};
		}

		template <typename Result>
		static Result Succeeded()
		{
			Result result;
			result.status = NativeMenuInput::Status::Success;
			return result;
		}
	};

	TEST_F(HostPointerInputTest, TheMissionHudTakesItsClicksWithTheirMode)
	{
		input.Move(0.5f, 0.95f);
		ASSERT_TRUE(hud_point.has_value());
		on_hud = true;
		input.Press(HostPointerInput::Button::Primary, SelectionMode::Toggle);
		input.Release(HostPointerInput::Button::Primary, SelectionMode::Toggle);
		input.Press(HostPointerInput::Button::Secondary);
		input.Release(HostPointerInput::Button::Secondary, SelectionMode::Replace);
		const std::vector<std::pair<bool, SelectionMode>> expected{{true, SelectionMode::Toggle}, {false, SelectionMode::Replace}};
		EXPECT_EQ(hud_presses, expected);
		EXPECT_TRUE(edges.empty());
		on_hud = false;
		input.Press(HostPointerInput::Button::Primary);
		EXPECT_EQ(edges.size(), 1u);
		input.Leave();
		EXPECT_FALSE(hud_point.has_value());
	}

	TEST_F(HostPointerInputTest, OnTheMissionHudOnlyTheVeryEdgeScrolls)
	{
		on_hud = true;
		input.Move(0.01f, 0.95f);
		input.Tick();
		EXPECT_EQ(scroll, Still);
		input.Move(0.0f, 0.95f);
		input.Tick();
		EXPECT_EQ(scroll, std::pair(-1.0f, 0.0f));
	}

	TEST_F(HostPointerInputTest, MissionClicksReachTheGuestPointer)
	{
		EXPECT_TRUE(input.Press(HostPointerInput::Button::Primary));
		EXPECT_TRUE(input.Release(HostPointerInput::Button::Primary, Replace));
		EXPECT_TRUE(input.Press(HostPointerInput::Button::Secondary));
		EXPECT_TRUE(input.Release(HostPointerInput::Button::Secondary, Replace));
		// The guest first sees what is under the cursor.
		EXPECT_EQ(edges.size(), 2u);
		WaitForContext();
		const std::vector<Edge> expected{
			{MouseButton::Primary, ButtonEdge::Press},
			{MouseButton::Primary, ButtonEdge::Release},
			{MouseButton::Secondary, ButtonEdge::Press},
			{MouseButton::Secondary, ButtonEdge::Release},
		};
		EXPECT_EQ(edges, expected);
	}

	TEST_F(HostPointerInputTest, ARightClickOfAMouseAtRestWaitsForNothing)
	{
		input.Move(0.3f, 0.4f);
		WaitForContext();
		input.Press(HostPointerInput::Button::Secondary);
		EXPECT_EQ(edges.size(), 1u);
	}

	TEST_F(HostPointerInputTest, ARightClickGoesToWhereItWasThoughTheMouseGoesOn)
	{
		input.Move(0.3f, 0.4f);
		input.Press(HostPointerInput::Button::Secondary);
		input.Release(HostPointerInput::Button::Secondary, Replace);
		pointer_moves.clear();
		input.Move(0.6f, 0.4f);
		input.Tick();
		EXPECT_TRUE(pointer_moves.empty());
		input.Tick();
		EXPECT_EQ(edges.size(), 2u);
		EXPECT_EQ(pointer_moves, (std::vector<std::pair<float, float>>{{0.6f, 0.4f}}));
		// Another click does not wait behind it.
		input.Press(HostPointerInput::Button::Secondary);
		input.Move(0.7f, 0.4f);
		input.Press(HostPointerInput::Button::Primary);
		EXPECT_EQ(edges.size(), 4u);
	}

	TEST_F(HostPointerInputTest, MissionDoubleClickIsASecondClick)
	{
		// The guest times the two releases itself (GAvPPointer::SelectChanging, 0.5 s).
		input.Press(HostPointerInput::Button::Primary);
		input.Release(HostPointerInput::Button::Primary, Replace);
		input.DoubleClick(HostPointerInput::Button::Primary);
		input.Release(HostPointerInput::Button::Primary, Replace);
		const std::vector<Edge> expected{
			{MouseButton::Primary, ButtonEdge::Press},
			{MouseButton::Primary, ButtonEdge::Release},
			{MouseButton::Primary, ButtonEdge::Press},
			{MouseButton::Primary, ButtonEdge::Release},
		};
		EXPECT_EQ(edges, expected);
	}

	TEST_F(HostPointerInputTest, CursorAtTheEdgeScrollsTheCamera)
	{
		input.Move(0.999f, 0.5f);
		input.Tick();
		EXPECT_EQ(scroll, std::pair(1.0f, 0.0f));
		input.Move(0.0f, 0.0f);
		input.Tick();
		EXPECT_EQ(scroll, std::pair(-1.0f, -1.0f));
		input.Move(0.5f, 0.5f);
		input.Tick();
		EXPECT_EQ(scroll, Still);
	}

	TEST_F(HostPointerInputTest, InAWindowMoreOfTheEdgeScrollsButNotWhileABoxIsDrawn)
	{
		input.Move(0.985f, 0.5f);
		input.Tick();
		EXPECT_EQ(scroll, Still);
		in_window = true;
		input.Tick();
		EXPECT_EQ(scroll, std::pair(1.0f, 0.0f));
		input.Press(HostPointerInput::Button::Primary);
		input.Tick();
		EXPECT_EQ(scroll, Still);
	}

	TEST_F(HostPointerInputTest, EdgeScrollStopsOutsideTheWindowAndInMenus)
	{
		input.Move(0.0f, 0.5f);
		input.Leave();
		input.Tick();
		input.Move(0.0f, 0.5f);
		menu_open = true;
		input.Tick();
		EXPECT_EQ(scroll, Still);
	}

	TEST_F(HostPointerInputTest, MinimapClickAndDragMoveTheCameraNotTheSelection)
	{
		on_minimap = true;
		input.Move(0.8f, 0.8f);
		input.Press(HostPointerInput::Button::Primary);
		input.Move(0.82f, 0.8f);
		input.Release(HostPointerInput::Button::Primary, Replace);
		EXPECT_EQ(jumps, 2);
		EXPECT_TRUE(edges.empty());
		on_minimap = false;
		input.Move(0.5f, 0.5f);
		input.Press(HostPointerInput::Button::Primary);
		input.Release(HostPointerInput::Button::Primary, Replace);
		EXPECT_EQ(edges.size(), 2u);
	}

	TEST_F(HostPointerInputTest, ShiftAndCtrlReachOnlyTheMissionPrimaryRelease)
	{
		input.Press(HostPointerInput::Button::Primary);
		input.Release(HostPointerInput::Button::Primary, SelectionMode::Toggle);
		input.Press(HostPointerInput::Button::Secondary);
		input.Release(HostPointerInput::Button::Secondary, SelectionMode::SameType);
		WaitForContext();
		const std::vector<Edge> expected{
			{MouseButton::Primary, ButtonEdge::Press},
			{MouseButton::Primary, ButtonEdge::Release, SelectionMode::Toggle},
			{MouseButton::Secondary, ButtonEdge::Press},
			{MouseButton::Secondary, ButtonEdge::Release},
		};
		EXPECT_EQ(edges, expected);
	}

	TEST_F(HostPointerInputTest, MenuDoubleClickActivatesOnce)
	{
		menu_open = true;
		on_item = true;
		input.Move(0.5f, 0.5f);
		input.Press(HostPointerInput::Button::Primary);
		input.Release(HostPointerInput::Button::Primary, Replace);
		input.DoubleClick(HostPointerInput::Button::Primary);
		input.Release(HostPointerInput::Button::Primary, Replace);
		EXPECT_EQ(menu_actions, std::vector{NativeMenuInput::Action::Activate});
		EXPECT_TRUE(edges.empty());
	}

	TEST_F(HostPointerInputTest, TheControlsPageTakesItsClicksBeforeTheMenu)
	{
		menu_open = true;
		on_item = true;
		controls_take_presses = true;
		input.Move(0.5f, 0.5f);
		EXPECT_TRUE(input.Press(HostPointerInput::Button::Primary, SelectionMode::Replace));
		EXPECT_TRUE(menu_actions.empty());
		input.Press(HostPointerInput::Button::Secondary, SelectionMode::Replace);
		EXPECT_EQ(menu_actions, std::vector{NativeMenuInput::Action::Cancel});
	}

	TEST_F(HostPointerInputTest, ClickOnAMenuItemActivatesIt)
	{
		menu_open = true;
		on_item = true;
		input.Move(0.5f, 0.5f);
		input.Press(HostPointerInput::Button::Primary);
		input.Release(HostPointerInput::Button::Primary, Replace);
		EXPECT_EQ(menu_actions, std::vector{NativeMenuInput::Action::Activate});
	}

	TEST_F(HostPointerInputTest, AMenuClickWaitsForTheItemToTakeTheFocus)
	{
		menu_open = true;
		on_item = true;
		focused = false;
		input.Move(0.5f, 0.5f);
		input.Press(HostPointerInput::Button::Primary);
		input.Tick();
		EXPECT_TRUE(menu_actions.empty());
		focused = true;
		input.Tick();
		input.Tick();
		EXPECT_EQ(menu_actions, std::vector{NativeMenuInput::Action::Activate});
	}

	TEST_F(HostPointerInputTest, AMenuClickOnNothingDoesNothing)
	{
		menu_open = true;
		input.Move(0.5f, 0.5f);
		input.Press(HostPointerInput::Button::Primary);
		input.Tick();
		EXPECT_TRUE(menu_actions.empty());
		EXPECT_TRUE(edges.empty());
	}

	TEST_F(HostPointerInputTest, AClickAnywhereAnswersAMessageWithNothingToChoose)
	{
		menu_open = true;
		item_has_focus = false;
		input.Move(0.5f, 0.5f);
		input.Press(HostPointerInput::Button::Primary);
		EXPECT_EQ(menu_actions, std::vector{NativeMenuInput::Action::Activate});
	}

	TEST_F(HostPointerInputTest, ClickOnAHudItemDoesNotReachTheGround)
	{
		on_item = true;
		input.Move(0.1f, 0.9f);
		input.Press(HostPointerInput::Button::Primary);
		input.Release(HostPointerInput::Button::Primary, Replace);
		EXPECT_EQ(hud_clicks, 1);
		EXPECT_TRUE(edges.empty());
	}

	TEST_F(HostPointerInputTest, ClickAnywhereLeavesAScreenThatOnlyWaits)
	{
		menu_open = true;
		menu_source = NativeMenuInput::Source::MissionGoalsLoad;
		input.Press(HostPointerInput::Button::Primary);
		EXPECT_EQ(menu_actions, std::vector{NativeMenuInput::Action::Activate});
	}

	TEST_F(HostPointerInputTest, AMissionsEndIsAnsweredOnlyOnItsPrompt)
	{
		menu_open = true;
		menu_vtable = NativeMenuInput::ContinueMessageVtable;
		item_has_focus = false;
		input.Move(0.6f, 0.4f);
		for (const HostPointerInput::Button button : {HostPointerInput::Button::Primary, HostPointerInput::Button::Secondary})
		{
			EXPECT_TRUE(input.Press(button));
			EXPECT_TRUE(input.Release(button, Replace));
		}
		EXPECT_TRUE(menu_actions.empty());
		EXPECT_TRUE(edges.empty());
		on_prompt = true;
		input.Press(HostPointerInput::Button::Primary);
		EXPECT_EQ(prompt_activations, 1);
	}

	TEST_F(HostPointerInputTest, AClickSkipsAFilm)
	{
		mission = false;
		input.Press(HostPointerInput::Button::Primary);
		EXPECT_EQ(menu_actions, std::vector{NativeMenuInput::Action::Activate});
	}

	TEST_F(HostPointerInputTest, TheFirstClickAfterTheIntroLandsUnderTheCursor)
	{
		mission = false;
		input.Move(0.3f, 0.4f);
		mission = true;
		pointer_moves.clear();
		input.Press(HostPointerInput::Button::Primary);
		EXPECT_EQ(pointer_moves, (std::vector<std::pair<float, float>>{{0.3f, 0.4f}}));
		EXPECT_EQ(edges.size(), 1u);
	}

	TEST_F(HostPointerInputTest, TheFirstClickAfterALoadLandsUnderTheCursor)
	{
		input.Move(0.3f, 0.4f);
		// The load gives the guest another pointer; this one stays where it is.
		pointer_moves.clear();
		input.Press(HostPointerInput::Button::Secondary);
		EXPECT_EQ(pointer_moves, (std::vector<std::pair<float, float>>{{0.3f, 0.4f}}));
	}

	TEST_F(HostPointerInputTest, RightClickInAMenuGoesBack)
	{
		menu_open = true;
		input.Press(HostPointerInput::Button::Secondary);
		input.Release(HostPointerInput::Button::Secondary, Replace);
		EXPECT_EQ(menu_actions, std::vector{NativeMenuInput::Action::Cancel});
		EXPECT_TRUE(edges.empty());
	}

	TEST_F(HostPointerInputTest, WheelInAMenuMovesTheFocusOncePerWholeStep)
	{
		menu_open = true;
		input.Wheel(1.0f);
		input.Wheel(-0.5f);
		input.Wheel(-0.5f);
		const std::vector expected{NativeMenuInput::Action::Up, NativeMenuInput::Action::Down};
		EXPECT_EQ(menu_actions, expected);
		EXPECT_EQ(zoomed, 0.0f);
	}

	TEST_F(HostPointerInputTest, WheelInAMissionZooms)
	{
		input.Wheel(0.5f);
		EXPECT_EQ(zoomed, 0.5f);
		EXPECT_TRUE(menu_actions.empty());
	}

	TEST_F(HostPointerInputTest, AMiddleDragTurnsAndDoesNotScrollAtTheEdge)
	{
		input.Move(0.5f, 0.5f);
		input.BeginTurn();
		input.Move(0.6f, 0.5f);
		EXPECT_TRUE(turns.empty());
		input.Move(1.0f, 0.7f);
		ASSERT_EQ(turns.size(), 1u);
		EXPECT_NEAR(turns[0].first, 0.4f * HostPointerInput::TurnPerWidth, 0.001f);
		EXPECT_NEAR(turns[0].second, 0.2f * HostPointerInput::TiltPerHeight, 0.001f);
		input.Tick();
		EXPECT_EQ(scroll, Still);
		input.EndTurn();
		EXPECT_EQ(straightened, 0);
		input.Move(0.5f, 0.5f);
		EXPECT_EQ(turns.size(), 1u);
		EXPECT_TRUE(edges.empty());
	}

	TEST_F(HostPointerInputTest, AMiddleClickStraightensTheView)
	{
		input.Move(0.5f, 0.5f);
		input.BeginTurn();
		input.Move(0.503f, 0.5f);
		input.EndTurn();
		EXPECT_EQ(straightened, 1);
		EXPECT_TRUE(turns.empty());
		menu_open = true;
		input.BeginTurn();
		input.EndTurn();
		EXPECT_EQ(straightened, 1);
	}

	TEST_F(HostPointerInputTest, ClickOnAKeyCapDoesNotReachTheGround)
	{
		on_prompt = true;
		input.Move(0.5f, 0.9f);
		input.Press(HostPointerInput::Button::Primary);
		input.Release(HostPointerInput::Button::Primary, Replace);
		EXPECT_EQ(prompt_activations, 1);
		EXPECT_TRUE(edges.empty());
	}
} // namespace
