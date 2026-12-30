// Fills a wide window with AVP:E's picture. Fork-local; not for upstream PCSX2.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/HudAnchors.h"
#include "AVPE/PresentedDisplay.h"

#include "common/Pcsx2Defs.h"

#include <array>
#include <atomic>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <vector>

namespace AVPE
{
	// The guest's 4:3 frame is stretched over the whole window. So that nothing looks stretched, the
	// camera sees more of the world at both sides, and everything flat (menus, letters, the minimap)
	// is drawn narrower, around the middle: "flat" pixels are where the guest believes it draws,
	// "frame" pixels where it does. The mission's own screens are then spread to the window's edges.
	class NativeWideView final
	{
	public:
		static inline constexpr float GuestShape = 4.0f / 3.0f;
		static inline constexpr float FrameWidth = 640.0f;
		static inline constexpr float FrameHeight = 448.0f;
		// What comes this near to both sides covers the whole picture.
		static inline constexpr float BackdropMargin = 8.0f;

		// A briefing's picture covers the frame up to here; its text stands beside it.
		static inline constexpr float BriefingPicture = 320.0f;

		// GMissionGoalsScreen's constructor has the picture drawn between these, once; it has the whole frame's width,
		// and is black where the text will stand.
		static inline constexpr u32 BriefingPicturePc = Symbol::__ct__19GMissionGoalsScreenFv + 0x48;
		static inline constexpr u32 BriefingPictureEndPc = Symbol::__ct__19GMissionGoalsScreenFv + 0x50;

		// EndFrame, before it sends the window slots to VU1.
		static inline constexpr u32 FramePc = Symbol::CRendAPI_EndFrame_vif1_kick;
		// ProcessSprites, one packet of letters or billboards complete: $s2 the packet, $s4 its end.
		static inline constexpr u32 SpritePacketPc = Symbol::ProcessSprites__FUiP11SpriteBatchP13SpriteElementR7CVectorP8MaterialUiUi + 0x5A4;
		// SFXEndPrim, after SFXBuildState.
		static inline constexpr u32 ShapePc = Symbol::SFXEndPrim__Fv + 0x3C;

		// PS2ProcessVerts, its own copy of the mesh's matrix made: $s4 the submesh.
		static inline constexpr u32 MeshPc = Symbol::PS2ProcessVerts__FP10PS2SubMeshP8MaterialfPC8CVector4R7CVectori + 0xB0;

		struct Guest
		{
			std::function<bool(u32, void*, u32)> read;
			std::function<bool(u32, const void*, u32)> write;

			static Guest Live();
		};

		// As the guest keeps it, in pixels.
		struct Viewport
		{
			float centre_x;
			float half_width;
			float centre_y;
			float half_height;

			bool FullWidth() const { return half_width * 2.0f >= FrameWidth - BackdropMargin; }
		};

		// GS thread: the shape the picture gets in a window of this one, and what the guest draws for from now on.
		float Present(float window_shape);
		// Any thread. Films are drawn for 4:3 and stay so.
		void SetFilm(bool playing) { m_film.store(playing, std::memory_order_relaxed); }
		bool IsFilm() const { return m_film.load(std::memory_order_relaxed); }

		// EE thread.
		void EndFrame(const Guest& guest);
		// The node drawn next.
		void BeginNode(u32 node, const Guest& guest);
		// The title's picture was made for 4:3 and stays so, before black instead of the scene behind it.
		bool ShowsTitle() const { return m_title.load(std::memory_order_relaxed); }
		// GS thread, into the current ImGui frame.
		void CoverSides(const DisplayRect& display) const;
		void SetBriefingPicture(const bool drawing) { m_briefing_picture = drawing; }
		void NarrowSprites(u32 packet, u32 end, const Guest& guest);
		void NarrowShape(u32 stack, const Guest& guest) const;
		void NarrowMesh(u32 submesh, u32 stack, const Guest& guest);

		// How far a node's item, or the minimap at this place, is moved to the window's edge, in flat pixels.
		float FlatSpread(u32 node) const;
		float MapSpread(float flat_x) const;

		// 1 in a 4:3 window, less in a wider one.
		float Narrowing() const { return m_narrowing.load(std::memory_order_relaxed); }
		static float ToFrame(const float flat_x, const float narrowing) { return Middle + (flat_x - Middle) * narrowing; }
		static float ToFlat(const float frame_x, const float narrowing) { return Middle + (frame_x - Middle) / narrowing; }

		static bool ShouldInstrumentEePc(const u32 pc) { return pc == FramePc || pc == SpritePacketPc || pc == ShapePc || pc == MeshPc || pc == BriefingPicturePc || pc == BriefingPictureEndPc; }
		// CRenderer's: a frame that begins with a wiped picture. Any other is one thing alone, drawn over what is there.
		static inline constexpr u32 WholeFrameOffset = 0x58;
		static bool IsWholeFrame(const Guest& guest);

		static NativeWideView& Process();

	private:
		static inline constexpr float Middle = FrameWidth * 0.5f;

		// A mesh whose strips were moved apart, as it was.
		struct SplitMesh
		{
			std::vector<float> places;
			float written_unit;
			s16 written_first;
			float narrowing;
			bool spread;
		};

		struct MeshBlock
		{
			u32 address = 0;
			u32 next = 0;
			u32 first_vertex = 0;
			// x, y, z, then the texture's u, whose lowest bit says that the vertex ends a triangle.
			std::vector<std::array<s16, 8>> vertices;
			// Across, as the game made them.
			std::vector<float> places;
			bool split = false;
			bool settled = false;
		};

		// From one side to the other, in flat pixels.
		struct Extent
		{
			float least = std::numeric_limits<float>::infinity();
			float most = -std::numeric_limits<float>::infinity();

			bool Empty() const { return most < least; }
			float Centre() const { return (least + most) * 0.5f; }
			void Add(float left, float right);
		};

		// The briefing before a mission is on the screen.
		static bool InBriefing(const Guest& guest);
		// In frame pixels: to the middle of what its picture leaves.
		static float BriefingSpread(const Extent& piece, float narrowing);
		// How far to move sprites at this place.
		float PlaceBriefingPiece(u32 packet, u32 end, float place, bool full_width, const Guest& guest);
		float BackdropGrowth(const Guest& guest, u32 submesh, float scale, float offset) const;
		std::optional<Extent> MeshExtent(const Guest& guest, u32 submesh, float scale, float offset) const;

		// In frame pixels.
		static float Spread(HudAnchors::Side side, float narrowing);
		float SpreadOf(std::optional<HudAnchors::Side> side, float flat_x) const;
		void PlaceWindow(const Guest& guest, u32 window, const Viewport& viewport, bool panel) const;
		void NarrowMatrix(const Guest& guest, u32 address, u32 window, const Viewport& viewport, std::optional<u32> submesh) const;
		std::optional<MeshBlock> ReadBlock(const Guest& guest, u32 address) const;
		void SpreadBlock(const Guest& guest, MeshBlock& block, float scale, float offset) const;
		float SpreadStrips(const Guest& guest, u32 submesh, float scale, float offset) const;

		std::atomic<float> m_shape{GuestShape};
		std::atomic<bool> m_film{false};
		// The guest's cursor is a flat sprite at a place in the world's picture.
		bool m_cursor = false;
		u32 m_node = 0;
		bool m_title_drawn = false;
		std::atomic<bool> m_title{false};
		HudAnchors m_anchors;
		bool m_briefing_picture = false;
		// The briefing's letters drawn in this frame, and those of the line below, one by one, in this and the last.
		Extent m_briefing_text;
		Extent m_briefing_line;
		Extent m_last_briefing_line;
		// By the address of the block.
		mutable std::map<u32, SplitMesh> m_split;
		// Changes between two frames only.
		std::atomic<float> m_narrowing{1.0f};
	};
} // namespace AVPE
