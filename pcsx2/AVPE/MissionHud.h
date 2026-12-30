// The PC mission HUD: one bar with the minimap, the selection and the orders. Fork-local.

#pragma once

#include "AVPE/EECallShuttle.h"
#include "AVPE/GuestSymbols.h"
#include "AVPE/MissionHudLayout.h"
#include "AVPE/MissionHudModel.h"
#include "AVPE/MissionHudShop.h"
#include "AVPE/NativeInput.h"
#include "AVPE/PresentedDisplay.h"

#include <functional>
#include <mutex>
#include <optional>
#include <unordered_set>
#include <vector>

namespace AVPE
{
	// AVP:E's own HUD is made for a controller. While the player uses the keyboard and mouse this
	// one takes its place: the original's pictures are not drawn, but its objects keep running,
	// so it comes back whole when a controller is touched.
	class MissionHud final
	{
	public:
		// GInputDevice::Process entry, once a frame before the guest's own objects run.
		static inline constexpr u32 FramePc = Symbol::Process__12GInputDeviceFv;
		// CRender::Display's call to draw the node in $a1's place, $s0, through $t9.
		static inline constexpr u32 RenderNodePc = Symbol::CRender_Display_render;
		static inline constexpr u32 RenderNothing = Symbol::Render__13CRendResourceFP7CRender;
		// GInputDevice's CPS2Input and its pad report: the buttons, active low, in the first
		// word's high half, then the four stick axes.
		static inline constexpr u32 PadOffset = 0x34;
		static inline constexpr u32 PadReportOffset = 0x43C;
		// GMiniMapButton's two corners, small and enlarged, as GMiniMap::SetUpCorners reads them.
		static inline constexpr u32 MapCornersOffset = 0x248;
		static inline constexpr u32 MapCornerWords = 8;
		// GInGameMenu's places for waypoints and for a patrol, and GAvPPointer's in the world.
		static inline constexpr u32 WaypointsOffset = 0x300;
		static inline constexpr u32 PatrolOffset = 0x330;
		static inline constexpr u32 GatherOffset = 0x318;
		static inline constexpr u32 PointerPlaceOffset = 0x1A0;
		// The part of the world GAvPCamera is in, a halfword.
		static inline constexpr u32 ViewportOffset = 0x220;
		// CCommandCancelMessage: it, whom it is from, and its kind of receiver.
		static inline constexpr std::array<u32, 3> StopMessage{0x7D, 0, 5};
		// CGatherResourcesMessage, whose places follow with the reach of the first between them.
		static inline constexpr std::array<u32, 3> GatherMessage{0x7A, 0, 8};
		static inline constexpr float GatherReach = 10.0f;
		// GUnit's virtuals to tell its class and to take an upgrade, and its two marks that exclude it.
		static inline constexpr u32 IsDerivedVirtual = 0x24;
		static inline constexpr u32 UpgradeVirtual = 0x118;
		static inline constexpr u32 UpgradeMarksOffset = 0x268;
		// Set on a unit that sees by vision modes.
		static inline constexpr u32 VisionOffset = 0xA08;

		struct Guest
		{
			NativeInputCallbacks::Access read;
			std::function<bool(u32 address, u32 value)> write;

			static Guest Live();
		};

		// EE thread.
		void BeginFrame(u32 input_device, const Guest& guest);
		// Puts the guest's minimap in the bar's room for it, or back where it was.
		void PlaceMap(const Guest& guest);
		// Whether this CRender node must not be drawn; the frame's first call reads the HUD anew.
		bool Replaces(u32 node, const Guest& guest);

		// Host thread, with points normalized to the picture. True when the HUD took the input.
		void Point(std::optional<NormalizedPoint> point);
		// Any thread. Where the hand has the cursor now, with the primary button down or not. The game hears of it by Point, with
		// what the buttons do there; this is for what is drawn.
		void SeeHand(std::optional<NormalizedPoint> point, bool selects);
		bool Press(bool primary, NativeInput::SelectionMode mode);
		// The primary button is up.
		void Release();
		bool Key(u32 key, bool shift = false);
		// These do nothing and tell so while this HUD is away.
		// As the order's button: false too when the selected units do not have it, or the shop is in its place.
		bool Order(HudCommand command);
		bool AddToGroup(u32 group) const;
		bool SelectOnScreen();
		bool SelectArmy();
		// Esc: drops an order that waits for its place, or closes the shop.
		bool Cancel();
		// Shift is up: the units go the way that was clicked with it held.
		void EndRoute();
		// Sends the units to gather once the guest has the places.
		void Tick();
		// Enter: sends the dropship that is being filled.
		bool Confirm();
		bool IsShown() const;
		bool IsUnderPointer() const;

		// GS thread.
		void Render(const DisplayRect& display) const;
		void Reset();

		using Place3 = std::array<float, 3>;
		// The guest calls that give one order at the pointer, or at this place of the world.
		static std::vector<EECallShuttle::Request> OrderCalls(HudCommand command, u32 hud, u32 pointer, bool on_enemy, bool first_place,
			const std::optional<Place3>& elsewhere = std::nullopt);
		// The guest call that has the units gather around the first place, and for Aliens bring it to the second.
		static EECallShuttle::Request GatherCall(u32 pointer, const Place3& from, const Place3& to);

		// The guest call that buys the units already written to SelectedCRC.
		static EECallShuttle::Request PurchaseCall(u32 cost, u32 supply, u32 base);
		// The guest calls that mark an upgrade, pay for it and give it to units by these calls. A unit's
		// vision follows the mark; a class's gear comes before it.
		static std::vector<EECallShuttle::Request> UpgradeCalls(
			const std::vector<EECallShuttle::Request>& units, bool vision, u32 id, u32 cost, u32 player);

		static MissionHud& Process();

	private:
		struct View
		{
			MissionHudModel model;
			std::optional<NormalizedPoint> cursor;
			// What is newer than that, and where it last was with the primary button down.
			std::optional<NormalizedPoint> hand;
			std::optional<NormalizedPoint> selects_to;
			std::optional<HudCommand> armed;
			// What the primary button went down on, while it is.
			HudTarget held;
			// Waypoints given so far for the armed route.
			u32 places = 0;
			// The gathering that Tick sends has this many places.
			u32 gathering = 0;
			// It goes when Shift is let go.
			bool shift_route = false;
			MissionHudShop shop;
		};

		View Capture() const;
		// EE thread, with the mutex held.
		void StepPortraits() const;
		HudTarget TargetAt(const View& view) const;
		void Choose(HudCommand command, const View& view);
		void Place(HudCommand command, bool first_place, bool on_map = false);
		void AddToShiftRoute(const View& view, bool on_map);
		void SendRoute();
		void SendGathering(u32 places);
		void Select(const std::vector<u32>& handles);
		void OpenShop(const MissionHudModel& model);
		void ActInShop(HudTarget target, bool add, const View& view);
		void Purchase(const View& view);
		void Upgrade(const MissionHudShop::Item& item);

		mutable std::mutex m_mutex;
		View m_view;

		// EE thread only.
		bool m_stale = true;
		std::unordered_set<u32> m_replaced;
		u32 m_map_button = 0;
		std::array<u32, MapCornerWords> m_original_corners{};
		std::array<u32, MapCornerWords> m_placed_corners{};
		DisplayRect m_map;
	};
} // namespace AVPE
