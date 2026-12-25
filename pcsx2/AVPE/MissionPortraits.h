// Pictures of unit models for the PC mission HUD, taken from the game's own 3D display. Fork-local.

#pragma once

#include "AVPE/EECallShuttle.h"
#include "AVPE/GuestSymbols.h"
#include "AVPE/PresentedDisplay.h"

#include "common/Pcsx2Defs.h"

#include <array>
#include <map>
#include <mutex>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

class GSTexture;

namespace AVPE
{
	// The ordering menu shows a turning model in a layer of its own. One such display, made and shown behind the
	// HUD's bar, poses each model in turn; the picture is copied out of the frame before the bar is drawn over it.
	// A unit's head and weapon are no part of its model, so for a unit the display draws the unit itself, as it moves.
	class MissionPortraits
	{
	public:
		struct Guest
		{
			bool (*read)(u32 address, void* destination, u32 size);
			bool (*write)(u32 address, const void* source, u32 size);

			static Guest Live();
		};

		static inline constexpr u32 DisplayInstance = Symbol::pThe__18GOrdering3dDisplay;
		static inline constexpr u32 ParentOffset = 0x0C;
		// Of a CRendStaticSkeleton, on a unit as on the display, where it may be a CRendPS2Mesh.
		static inline constexpr u32 ModelOffset = 0xF0;
		static inline constexpr u32 AnglesOffset = 0x4C;
		// The CRender node of a unit and of the display, and in it what it draws, where and how.
		static inline constexpr u32 NodeOffset = 0x70;
		static inline constexpr u32 NodePlaceOffset = 0x08;
		static inline constexpr u32 NodeAnglesOffset = 0x0C;
		static inline constexpr u32 NodeInstanceOffset = 0x1C;
		static inline constexpr u32 NodeLightOffset = 0x28;
		static inline constexpr u32 NodeFlagsOffset = 0x44;
		// Drawn wherever its feet are.
		static inline constexpr u32 NodeAlwaysDrawn = 0x8;
		// The frame a CRendDynamicSkeleton's matrices were worked out in.
		static inline constexpr u32 InstanceFrameOffset = 0x44;
		// Its bones: attachment points and children in arrays as long as each other, then a row vector's matrix.
		static inline constexpr u32 InstanceBonesOffset = 0x60;
		static inline constexpr u32 BoneCountOffset = 0x04;
		static inline constexpr u32 BonePointsOffset = 0x08;
		static inline constexpr u32 BoneChildrenOffset = 0x0C;
		static inline constexpr u32 BoneMatrixOffset = 0x10;
		static inline constexpr u32 HeadPointName = Symbol::HeadAttachPoint;
		static inline constexpr u32 RenderReturnPc = Symbol::CRender_Display_render_ret;
		static inline constexpr u32 ItemFlagsOffset = 0x10C;
		static inline constexpr u32 ItemShown = 0x4;
		static inline constexpr u32 PlaceOffset = 0x1C0;
		static inline constexpr u32 ViewBoxLeftOffset = 0x260;
		// Corners of a model's box, z up.
		static inline constexpr u32 ModelMaxOffset = 0x1C;
		static inline constexpr u32 ModelMinOffset = 0x28;
		static inline constexpr u32 LayersOffset = 0x80;
		static inline constexpr u32 LayerStride = 0x48;
		static inline constexpr u32 LayerFlagsOffset = 0x04;
		static inline constexpr u32 LayerClearsColour = 0x4;
		static inline constexpr u32 LayerClearsDepth = 0x8;
		static inline constexpr u32 LayerEnabled = 0x10;
		// Left, right, top, bottom, each 0 to 1.
		static inline constexpr u32 LayerPlaceOffset = 0x08;
		// What every layer is cleared to, 0 to 255; black but while the portraits' layer is drawn.
		static inline constexpr u32 ClearColour = Symbol::colour_931;
		static inline constexpr u32 Layer = 6;

		using Colour = std::array<float, 3>;
		using Vector = std::array<float, 3>;

		struct Subject
		{
			// The CRendStaticSkeleton its picture is kept under.
			u32 model = 0;
			// The unit to draw; 0 for the model alone.
			u32 unit = 0;

			bool operator==(const Subject&) const = default;
		};

		// What CRendDynamicSkeleton::Render is to draw instead.
		struct Drawn
		{
			u32 instance = 0;
			u32 node = 0;
		};

		// Where the display stands so that its camera, which looks along y, sees this much around the head. The
		// head's place is relative to the feet.
		static Vector StandingPlace(const Vector& head, float seen);
		// The same for a building or a gun, seen whole.
		static Vector StandingPlace(const Vector& box_min, const Vector& box_max);
		// How far the attachment points of a CRendDynamicSkeleton go, whose matrices are worked out, and where its head is.
		struct Reach
		{
			Vector min{};
			Vector max{};
			std::optional<Vector> head;
		};
		static std::optional<Reach> ReadReach(const Guest& guest, u32 instance);
		// The guest calls that make the display, and that show this model in it.
		static EECallShuttle::Request CreateCall();
		static std::vector<EECallShuttle::Request> ShowCalls(u32 display, u32 parent, u32 model);

		// EE thread, before the guest draws anything.
		void BeginFrame(const Guest& guest);
		// EE thread, once a frame: works towards a picture of each subject that has none, then films this unit.
		void Step(const Guest& guest, bool shown, std::span<const Subject> subjects, const Subject& filmed, const Colour& background);
		// EE thread, around the guest drawing this node.
		std::optional<Drawn> BeginRender(const Guest& guest, u32 node);
		void EndRender(const Guest& guest);
		// EE thread, in between: a part of a model is about to be drawn with its material.
		void Light(const Guest& guest, u32 submesh);
		// Host thread: makes the guest calls Step asks for.
		void Tick();
		// GS thread, before the frame is presented; the picture's part of the texture, 0 to 1.
		void Capture(GSTexture& frame, const DisplayRect& picture);
		// GS thread: the picture of the unit as it is now, else of its model, or null.
		GSTexture* Find(const Subject& subject) const;
		// GS thread: before its device goes.
		void ReleasePictures();
		void Reset();

		static MissionPortraits& Process();

	private:
		struct Asked
		{
			bool create = false;
			u32 display = 0;
			u32 model = 0;
		};

		struct Shot
		{
			Subject subject;
			bool filmed = false;
			// Normalized to the picture.
			DisplayRect place;
		};

		void Forget();
		void Rest(const Guest& guest);
		void Pose(const Guest& guest, u32 display, bool filmed, const Colour& background);
		GSTexture* Copy(GSTexture& frame, const DisplayRect& source, GSTexture* target);

		mutable std::mutex m_mutex;
		std::unordered_map<u32, GSTexture*> m_pictures;
		GSTexture* m_film = nullptr;
		u32 m_filmed_unit = 0;
		// Of models that are gone, for the GS thread to give back.
		std::vector<GSTexture*> m_unused;
		std::optional<Asked> m_asked;
		std::optional<Shot> m_shot;

		// EE thread only.
		u32 m_display = 0;
		Subject m_subject;
		u32 m_frames = 0;
		// The display holds the model, and its layer is on.
		bool m_posed = false;
		bool m_lit = false;
		// Relative to the display's place.
		std::optional<Reach> m_reach;
		// The unit's node as it was, while it is drawn for the display.
		std::optional<Drawn> m_drawn;
		std::array<u32, 2> m_drawn_place{};
		u32 m_drawn_light = 0;
		u32 m_drawn_flags = 0;
		// The display's node is being drawn: materials that glow for it, and what they had.
		bool m_drawing = false;
		std::map<u32, Colour> m_glowing;

		// Host thread only.
		u64 m_ticket = 0;
		u32 m_ticks = 0;
	};
} // namespace AVPE
