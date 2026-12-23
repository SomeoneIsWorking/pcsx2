// The PC mission HUD: one bar with the minimap, the selection and the orders. Fork-local.

#pragma once

#include "AVPE/EECallShuttle.h"
#include "AVPE/GuestSymbols.h"
#include "AVPE/MissionHudLayout.h"
#include "AVPE/MissionHudModel.h"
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
		static inline constexpr u32 PointerPlaceOffset = 0x1A0;
		// GfsPointer's virtuals to select nothing and to add one unit.
		static inline constexpr u32 DeselectVirtual = 0xB8;
		static inline constexpr u32 AddSelectVirtual = 0xFC;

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
		bool Press(bool primary, NativeInput::SelectionMode mode);
		bool Key(char letter);
		// Esc: drops an order that waits for its place.
		bool Cancel();
		bool IsShown() const;
		bool IsUnderPointer() const;

		// GS thread.
		void Render(const DisplayRect& display) const;
		void Reset();

		// The guest calls that give one order at the pointer.
		static std::vector<EECallShuttle::Request> OrderCalls(HudCommand command, u32 hud, u32 pointer, bool on_enemy, bool first_place);
		// The guest calls that select exactly these units.
		static std::vector<EECallShuttle::Request> SelectCalls(
			const std::vector<u32>& handles, u32 hud, u32 pointer, u32 deselect, u32 add_select);

		static MissionHud& Process();

	private:
		struct View
		{
			MissionHudModel model;
			std::optional<NormalizedPoint> cursor;
			std::optional<HudCommand> armed;
			// Waypoints given so far for the armed route.
			u32 places = 0;
		};

		View Capture() const;
		HudTarget TargetAt(const View& view) const;
		void Choose(HudCommand command, const View& view);
		void Place(HudCommand command, bool first_place);
		void SendRoute();
		void Select(std::vector<u32> handles);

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
