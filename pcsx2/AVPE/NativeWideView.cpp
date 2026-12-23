// Fills a wide window with AVP:E's picture. Fork-local; not for upstream PCSX2.

#include "AVPE/NativeWideView.h"

#include "AVPE/GuestObjects.h"
#include "AVPE/MissionHudModel.h"
#include "AVPE/NativePromptPlacement.h"
#include "vtlb.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

namespace AVPE
{
	namespace
	{
		using Placement = NativePromptPlacement;

		constexpr u32 WindowSlots = 8;
		// A window's own projection, before the camera's place is worked in.
		constexpr u32 WindowProjection = 0x40;
		constexpr u32 WindowClip = 0xC0;
		constexpr u32 WindowInverse = 0x100;
		constexpr u32 SlotScale = 0x40;

		constexpr u32 PacketWindow = 0x10;
		constexpr u32 PacketOriginX = 0x2C;
		constexpr u32 PacketOriginZ = 0x34;
		constexpr float NoOriginZ = -1.0f;
		constexpr u32 PacketLetterX = 0x3C;
		constexpr u32 PacketGlyphs = 0x60;
		constexpr u32 GlyphSize = 0x10;
		constexpr u32 MaxGlyphs = 64;

		constexpr u32 ShapeVertices = Symbol::WorkSpace + 0x2E6C;
		constexpr u32 ShapeVertexSize = 0x38;
		constexpr u32 ShapeVertexCount = Symbol::WorkSpace + 0x3FEC;
		constexpr u32 MaxShapeVertices = 0x53;
		// The packet SFXEndPrim is about to send: the window's number, then the shape's matrix.
		constexpr u32 ShapeWindow = Symbol::gSFXState + 0x10;
		constexpr u32 ShapeMatrix = Symbol::gSFXState + 0x40;
		// Window 6 looks straight ahead, so anything can be put at a pixel in it.
		constexpr u32 AheadWindow = 6;
		// Just past the near plane.
		constexpr float ShapeDepth = 2.5f;
		// $ra, saved.
		constexpr u32 ShapeCallerOffset = 0x20;
		constexpr float BackdropMargin = NativeWideView::BackdropMargin;
		constexpr u16 FrameRight = static_cast<u16>(NativeWideView::FrameWidth) - 1;
		constexpr u16 FrameBottom = static_cast<u16>(NativeWideView::FrameHeight) - 1;

		template <typename T>
		bool Read(const NativeWideView::Guest& guest, const u32 address, T* const value)
		{
			return guest.read(address, value, sizeof(T));
		}

		template <typename T>
		void Write(const NativeWideView::Guest& guest, const u32 address, const T& value)
		{
			guest.write(address, &value, sizeof(T));
		}

		// The camera draws the world in these; the others hold flat pictures.
		constexpr bool IsWorldWindow(const u32 window) { return window == 0 || window == 6; }

		// The matrices the guest worked out from a projection whose width has changed: world to clip
		// space, its inverse, and world to pixels. Window 6 has no camera of its own, so it keeps them.
		void Widen(const NativeWideView::Guest& guest, const u32 window, const float ratio)
		{
			const u32 data = Placement::WindowDataBase + window * Placement::WindowDataStride;
			std::array<float, 16> clip{};
			std::array<float, 16> inverse{};
			std::array<float, 16> pixels{};
			float centre = 0.0f;
			if (!Read(guest, data + WindowClip, &clip) || !Read(guest, data + WindowInverse, &inverse) ||
				!Read(guest, data + Placement::WindowProjectionOffset, &pixels) ||
				!Read(guest, data + Placement::WindowCentreXOffset, &centre))
			{
				return;
			}
			for (u32 row = 0; row < 4; row++)
			{
				clip[row * 4] *= ratio;
				inverse[row] /= ratio;
				const float middle = centre * pixels[row * 4 + 3];
				pixels[row * 4] = middle + (pixels[row * 4] - middle) * ratio;
			}
			Write(guest, data + WindowClip, clip);
			Write(guest, data + WindowInverse, inverse);
			Write(guest, data + Placement::WindowProjectionOffset, pixels);
		}

		bool ReadViewport(const NativeWideView::Guest& guest, const u32 window, NativeWideView::Viewport* const viewport)
		{
			return Read(guest, Placement::WindowDataBase + window * Placement::WindowDataStride + Placement::WindowCentreXOffset, viewport);
		}

		// Letters and shapes are cut at their window's edges, in frame pixels.
		void NarrowScissors(const NativeWideView::Guest& guest, const float narrowing)
		{
			for (u32 window = 0; window < WindowSlots; window++)
			{
				const u32 address = Placement::ViewportDataBase + Placement::ScissorWindow * Placement::ViewportDataStride + window * 8;
				// Left, right, top and bottom, all inside.
				std::array<u16, 4> scissor{};
				if (!Read(guest, address, &scissor) || scissor[1] == 0)
					continue;
				if (scissor[0] <= BackdropMargin && scissor[1] >= NativeWideView::FrameWidth - BackdropMargin)
				{
					// The guest cuts a pixel off each side, and sixteen at the bottom of window 6, which now also shows shapes.
					if (scissor[2] <= BackdropMargin && scissor[3] >= NativeWideView::FrameHeight - 2 * BackdropMargin - 1)
						Write(guest, address, std::array<u16, 4>{0, FrameRight, 0, FrameBottom});
					continue;
				}
				scissor[0] = static_cast<u16>(std::floor(NativeWideView::ToFrame(scissor[0], narrowing)));
				scissor[1] = static_cast<u16>(std::ceil(NativeWideView::ToFrame(scissor[1], narrowing)));
				Write(guest, address, scissor);
			}
		}

		bool Inside(const u32 pc, const u32 function, const u32 size) { return pc >= function && pc < function + size; }
	} // namespace

	NativeWideView::Guest NativeWideView::Guest::Live()
	{
		return {
			.read = GuestObjects::ReadBytes,
			.write = [](const u32 address, const void* const source, const u32 size) { return vtlb_memSafeWriteBytes(address, source, size); },
		};
	}

	float NativeWideView::Present(const float window_shape)
	{
		if (m_film.load(std::memory_order_relaxed))
			return GuestShape;
		const float shape = std::max(window_shape, GuestShape);
		m_shape.store(shape, std::memory_order_relaxed);
		return shape;
	}

	void NativeWideView::EndFrame(const Guest& guest)
	{
		const float drawn = Narrowing();
		const float next = GuestShape / m_shape.load(std::memory_order_relaxed);
		for (u32 window = 0; window < WindowSlots; window++)
		{
			if (window == Placement::ScissorWindow)
				continue;
			Viewport viewport{};
			const bool panel = window == AheadWindow && ReadViewport(guest, window, &viewport) && IsPanel(viewport, guest);
			if (IsWorldWindow(window))
			{
				// The next frame's camera multiplies its place into this projection.
				const u32 address = Placement::WindowDataBase + window * Placement::WindowDataStride + WindowProjection;
				std::array<float, 16> projection{};
				if (!Read(guest, address, &projection) || projection[11] != 1.0f || projection[0] <= 0.0f)
					continue;
				const float across = panel ? projection[5] * viewport.half_height / viewport.half_width : projection[5] / GuestShape * next;
				if (projection[0] != across)
				{
					Write(guest, address, across);
					Widen(guest, window, across / projection[0]);
				}
				if (!panel)
					continue;
			}
			const u32 slot = Placement::ViewportDataBase + window * Placement::ViewportDataStride;
			float scale = 0.0f;
			float origin = 0.0f;
			if (drawn != 1.0f && Read(guest, slot + SlotScale, &scale) && Read(guest, slot + Placement::SlotDrawOriginOffset, &origin))
			{
				Write(guest, slot + SlotScale, scale * drawn);
				Write(guest, slot + Placement::SlotDrawOriginOffset,
					Placement::GsPrimitiveCentre + (origin - Placement::GsPrimitiveCentre) * drawn);
			}
		}
		if (drawn != 1.0f)
			NarrowScissors(guest, drawn);
		m_narrowing.store(next, std::memory_order_relaxed);
	}

	// The Uplink shows its 3D model in window 6, cut down to a panel of the flat picture. The guest leaves
	// the window so when the screen closes, but shapes need the whole one again.
	bool NativeWideView::IsPanel(const Viewport& viewport, const Guest& guest)
	{
		constexpr u32 data = Placement::WindowDataBase + AheadWindow * Placement::WindowDataStride;
		if (viewport.half_width <= 0.0f)
			return false;
		if (viewport.FullWidth())
		{
			m_ahead_known = guest.read(data, m_ahead.data(), Placement::WindowDataStride);
			return false;
		}
		u32 uplink = 0;
		if (!Read(guest, Symbol::pThe__18GOrdering3dDisplay, &uplink) || uplink != 0 || !m_ahead_known)
			return true;
		guest.write(data, m_ahead.data(), Placement::WindowDataStride);
		return false;
	}

	void NativeWideView::BeginNode(const u32 node, const Guest& guest)
	{
		u32 pointer = 0;
		m_cursor = Read(guest, MissionHudModel::PointerInstance, &pointer) && node == pointer + MissionHudModel::PointerSpriteNode;
	}

	void NativeWideView::NarrowSprites(const u32 packet, const u32 end, const Guest& guest) const
	{
		const float narrowing = Narrowing();
		u32 window = 0;
		float origin_x = 0.0f;
		float origin_z = 0.0f;
		float letter_x = 0.0f;
		if (narrowing == 1.0f || end <= packet + PacketGlyphs || end > packet + PacketGlyphs + MaxGlyphs * GlyphSize ||
			!Read(guest, packet + PacketWindow, &window) || !Read(guest, packet + PacketOriginX, &origin_x) ||
			!Read(guest, packet + PacketOriginZ, &origin_z) || !Read(guest, packet + PacketLetterX, &letter_x))
		{
			return;
		}
		const bool in_world = IsWorldWindow(window);
		const bool has_origin = origin_x != 0.0f || origin_z != NoOriginZ;
		if (m_cursor && !in_world)
		{
			// VU1 adds the window's left edge, which EndFrame has moved in.
			letter_x -= ToFrame(0.0f, narrowing);
		}
		else if (!in_world || has_origin)
		{
			// In the world's windows a sprite without an origin, as a selection ring, is at its place already.
			letter_x *= narrowing;
			if (!in_world)
				Write(guest, packet + PacketOriginX, origin_x * narrowing);
		}
		Write(guest, packet + PacketLetterX, letter_x);
		for (u32 glyph = packet + PacketGlyphs; glyph < end; glyph += GlyphSize)
		{
			// Left, top, width, height, in sixteenths of a pixel.
			std::array<s16, 4> box{};
			if (!Read(guest, glyph, &box))
				return;
			box[0] = static_cast<s16>(std::lround(box[0] * narrowing));
			box[2] = static_cast<s16>(std::lround(box[2] * narrowing));
			Write(guest, glyph, box);
		}
	}

	void NativeWideView::NarrowShape(const u32 stack, const Guest& guest) const
	{
		const float narrowing = Narrowing();
		const u32 ahead = Placement::WindowDataBase + AheadWindow * Placement::WindowDataStride;
		u32 in_world = 0;
		u32 count = 0;
		u32 window = 0;
		u32 caller = 0;
		std::array<float, 16> projection{};
		Viewport viewport{};
		if (narrowing == 1.0f || !Read(guest, Symbol::gSFXTransform, &in_world) || in_world != 0 ||
			!Read(guest, ShapeVertexCount, &count) || count == 0 || count > MaxShapeVertices ||
			!Read(guest, Placement::CurrentWindowAddress, &window) || !Read(guest, stack + ShapeCallerOffset, &caller) ||
			!Read(guest, ahead + WindowClip, &projection) || !ReadViewport(guest, AheadWindow, &viewport))
		{
			return;
		}
		float least = FrameWidth;
		float most = 0.0f;
		for (u32 index = 0; index < count; index++)
		{
			float x = 0.0f;
			if (!Read(guest, ShapeVertices + index * ShapeVertexSize, &x))
				return;
			least = std::min(least, x);
			most = std::max(most, x);
		}
		// A fade, a dimmed background or the quad that clears a layer covers the whole picture.
		const bool whole = least <= BackdropMargin && most >= FrameWidth - BackdropMargin;
		// The world's shapes, and the selection disk around the cursor, are at their place in it already.
		const bool in_picture = window == 0 || (window == AheadWindow && viewport.FullWidth()) ||
		                        Inside(caller, Symbol::Render__12CRendEllipseFP7CRender, Symbol::Render__12CRendEllipseFP7CRender_size);
		const bool layer = Inside(caller, Symbol::BeginLayer__8CRendAPIFi, Symbol::BeginLayer__8CRendAPIFi_size);
		const bool placed = whole || (in_picture && !layer);
		const bool drawable = placed ? ToFlat(least, narrowing) >= 0.0f && ToFlat(most, narrowing) <= FrameWidth : least >= 0.0f && most <= FrameWidth;
		if (whole || drawable || !viewport.FullWidth() || projection[11] != 1.0f || projection[0] <= 0.0f || projection[5] <= 0.0f)
		{
			// Window 7, where the guest puts them, is narrowed already.
			for (u32 index = 0; placed && index < count; index++)
			{
				const u32 vertex = ShapeVertices + index * ShapeVertexSize;
				float x = 0.0f;
				if (Read(guest, vertex, &x))
					Write(guest, vertex, ToFlat(x, narrowing));
			}
			return;
		}
		// VU1 drops what lies outside window 7's 4:3 middle, so this goes through the window that fills
		// the picture. It would hide a world drawn after it, which only a whole-picture quad has to come before.
		const float scale = placed ? 1.0f : narrowing;
		const float across = ShapeDepth / (projection[0] * viewport.half_width);
		const float down = ShapeDepth / (projection[5] * viewport.half_height);
		std::array<float, 16> matrix{};
		matrix[0] = across * scale;
		matrix[5] = down;
		matrix[12] = (ToFrame(0.0f, scale) - viewport.centre_x) * across;
		matrix[13] = -viewport.centre_y * down;
		matrix[14] = ShapeDepth;
		matrix[15] = 1.0f;
		Write(guest, ShapeWindow, AheadWindow);
		Write(guest, ShapeMatrix, matrix);
	}

	NativeWideView& NativeWideView::Process()
	{
		static NativeWideView s_process_view;
		return s_process_view;
	}
} // namespace AVPE
