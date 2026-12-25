// Fills a wide window with AVP:E's picture. Fork-local; not for upstream PCSX2.

#include "AVPE/NativeWideView.h"

#include "AVPE/GuestObjects.h"
#include "AVPE/InputLayout.h"
#include "AVPE/MissionHudModel.h"
#include "AVPE/NativeDrawnItems.h"
#include "AVPE/NativePromptPlacement.h"
#include "vtlb.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace AVPE
{
	namespace
	{
		using Placement = NativePromptPlacement;

		constexpr u32 WindowSlots = 8;
		constexpr u32 ItemParentOffset = 0x0C;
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
		// A box is in sixteenths of a pixel.
		constexpr float GlyphUnit = 16.0f;
		constexpr float WidestLetter = 32.0f;

		constexpr u32 ShapeVertices = Symbol::WorkSpace + 0x2E6C;
		constexpr u32 ShapeVertexSize = 0x38;
		constexpr u32 ShapeVertexCount = Symbol::WorkSpace + 0x3FEC;
		constexpr u32 MaxShapeVertices = 0x53;
		// The packet SFXEndPrim is about to send: a shape's matrix, for one that has its own.
		constexpr u32 ShapeMatrix = Symbol::gSFXState + 0x40;
		// $ra, saved.
		constexpr u32 ShapeCallerOffset = 0x20;
		// The Uplink shows its 3D model in this window, cut down to a panel of the flat picture.
		constexpr u32 ModelWindow = 6;

		// PS2ProcessVerts' own copy of the mesh's matrix.
		constexpr u32 MeshMatrix = 0x160;
		// Where a submesh keeps its frames. One is a chain of blocks, each with its vertices' number, its packet's
		// offset and the next block's, then the scale of its int16 places.
		constexpr u32 SubMeshFrames = 0x10;
		constexpr u32 BlockPackets = 0x04;
		constexpr u32 BlockNext = 0x06;
		constexpr u32 BlockScale = 0x08;
		constexpr u32 PacketHeader = 0x10;
		constexpr u32 MaxMeshVertices = 256;
		constexpr size_t MaxMeshBlocks = 32;
		constexpr float LargestPlace = 32767.0f;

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

		// How a flat window turns its own places into pixels across: pixel = scale * x + offset.
		// Nothing for a window that looks at its picture in perspective or from the side, nor for a part of the
		// picture: VU1 drops what lies outside a window, so such a one is narrowed itself.
		std::optional<std::array<float, 2>> ReadAcross(const NativeWideView::Guest& guest, const u32 window, const NativeWideView::Viewport& viewport)
		{
			std::array<float, 16> clip{};
			if (!viewport.FullWidth() || !Read(guest, Placement::WindowDataBase + window * Placement::WindowDataStride + WindowClip, &clip) || clip[0] == 0.0f ||
				clip[4] != 0.0f || clip[8] != 0.0f || clip[3] != 0.0f || clip[7] != 0.0f || clip[11] != 0.0f || clip[15] != 1.0f)
			{
				return std::nullopt;
			}
			return std::array<float, 2>{clip[0] * viewport.half_width, viewport.centre_x + clip[12] * viewport.half_width};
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

	float NativeWideView::Spread(const HudAnchors::Side side, const float narrowing)
	{
		const float edge = ToFrame(0.0f, narrowing);
		return side == HudAnchors::Side::Left ? -edge : side == HudAnchors::Side::Right ? edge :
		                                                                                  0.0f;
	}

	float NativeWideView::SpreadOf(const std::optional<HudAnchors::Side> side, const float flat_x) const
	{
		return m_anchors.Any() ? Spread(side.value_or(HudAnchors::SideAt(flat_x)), Narrowing()) : 0.0f;
	}

	float NativeWideView::FlatSpread(const u32 node) const
	{
		return SpreadOf(m_anchors.SideOf(node).value_or(HudAnchors::Side::Middle), 0.0f) / Narrowing();
	}

	float NativeWideView::MapSpread(const float flat_x) const
	{
		return SpreadOf(std::nullopt, flat_x) / Narrowing();
	}

	void NativeWideView::Extent::Add(const float left, const float right)
	{
		least = std::min(least, left);
		most = std::max(most, right);
	}

	bool NativeWideView::IsWholeFrame(const Guest& guest)
	{
		u32 renderer = 0;
		u32 whole = 0;
		return !Read(guest, Symbol::pThe__9CRenderer, &renderer) || renderer == 0 || !Read(guest, renderer + WholeFrameOffset, &whole) || whole != 0;
	}

	bool NativeWideView::InBriefing(const Guest& guest)
	{
		u32 menu = 0;
		return Read(guest, Symbol::pThe__17GMissionGoalsMenu, &menu) && menu != 0;
	}

	float NativeWideView::BriefingSpread(const Extent& piece, const float narrowing)
	{
		if (piece.Empty())
			return 0.0f;
		const float beside = (BriefingPicture * narrowing + FrameWidth) * 0.5f;
		return beside - ToFrame(piece.Centre(), narrowing);
	}

	void NativeWideView::CoverSides(const DisplayRect& display) const
	{
		const DisplayRect flat = PresentedDisplay::Flat(display);
		if (!ShowsTitle() || flat.left <= display.left)
			return;
		ImDrawList* const draw = ImGui::GetBackgroundDrawList();
		draw->AddRectFilled({display.left, display.top}, {flat.left, display.bottom}, IM_COL32_BLACK);
		draw->AddRectFilled({flat.right, display.top}, {display.right, display.bottom}, IM_COL32_BLACK);
	}

	void NativeWideView::EndFrame(const Guest& guest)
	{
		m_title.store(std::exchange(m_title_drawn, false), std::memory_order_relaxed);
		const float drawn = Narrowing();
		const float next = GuestShape / m_shape.load(std::memory_order_relaxed);
		for (u32 window = 0; window < WindowSlots; window++)
		{
			if (window == Placement::ScissorWindow)
				continue;
			Viewport viewport{};
			ReadViewport(guest, window, &viewport);
			const bool panel = window == ModelWindow && viewport.half_width > 0.0f && !viewport.FullWidth();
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
			}
			if (drawn != 1.0f)
				PlaceWindow(guest, window, viewport, panel);
		}
		m_briefing_text = {};
		m_last_briefing_line = std::exchange(m_briefing_line, {});
		m_narrowing.store(next, std::memory_order_relaxed);
		m_anchors = next == 1.0f ? HudAnchors{} : HudAnchors::Capture(guest.read, InputLayout::Process().IsController());
	}

	// Pictures are narrowed one by one as they are drawn. Only what a window does to all of them is done here.
	void NativeWideView::PlaceWindow(const Guest& guest, const u32 window, const Viewport& viewport, const bool panel) const
	{
		const float narrowing = Narrowing();
		const bool text = !IsWorldWindow(window) && !viewport.FullWidth() && InBriefing(guest);
		const float spread = panel ? SpreadOf(std::nullopt, viewport.centre_x) : text ? BriefingSpread(m_briefing_text, narrowing) :
		                                                                                0.0f;
		if (panel || (!IsWorldWindow(window) && !ReadAcross(guest, window, viewport).has_value()))
		{
			const u32 slot = Placement::ViewportDataBase + window * Placement::ViewportDataStride;
			float scale = 0.0f;
			float origin = 0.0f;
			if (Read(guest, slot + SlotScale, &scale) && Read(guest, slot + Placement::SlotDrawOriginOffset, &origin))
			{
				Write(guest, slot + SlotScale, scale * narrowing);
				Write(guest, slot + Placement::SlotDrawOriginOffset,
					Placement::GsPrimitiveCentre + (origin - Placement::GsPrimitiveCentre) * narrowing + spread);
			}
		}
		// Left, right, top and bottom, all inside, in frame pixels.
		const u32 address = Placement::ViewportDataBase + Placement::ScissorWindow * Placement::ViewportDataStride + window * 8;
		std::array<u16, 4> scissor{};
		if (!Read(guest, address, &scissor) || scissor[1] == 0)
			return;
		if (scissor[0] <= BackdropMargin && scissor[1] >= FrameWidth - BackdropMargin)
		{
			// The guest cuts a pixel off each side.
			scissor[0] = 0;
			scissor[1] = FrameRight;
			if (scissor[2] <= BackdropMargin && scissor[3] >= FrameHeight - BackdropMargin)
			{
				scissor[2] = 0;
				scissor[3] = FrameBottom;
			}
		}
		else if (text)
		{
			scissor[0] = static_cast<u16>(BriefingPicture * narrowing);
			scissor[1] = FrameRight;
		}
		else
		{
			const auto place = [&](const float x) { return std::clamp(ToFrame(x, narrowing) + spread, 0.0f, static_cast<float>(FrameRight)); };
			scissor[0] = static_cast<u16>(std::floor(place(scissor[0])));
			scissor[1] = static_cast<u16>(std::ceil(place(scissor[1])));
		}
		Write(guest, address, scissor);
	}

	void NativeWideView::BeginNode(const u32 node, const Guest& guest)
	{
		u32 pointer = 0;
		m_node = node;
		m_cursor = Read(guest, MissionHudModel::PointerInstance, &pointer) && node == pointer + MissionHudModel::PointerSpriteNode;
		for (const u32 offset : {NativeDrawnItems::PictureNodeOffset, NativeDrawnItems::LabelNodeOffset})
		{
			u32 parent = 0;
			u32 vtable = 0;
			u32 parent_vtable = 0;
			Read(guest, node - offset, &vtable);
			if (Read(guest, node - offset + ItemParentOffset, &parent) && GuestObjects::IsPlausibleAddress(parent))
				Read(guest, parent, &parent_vtable);
			m_title_drawn |= vtable == Symbol::__vt__15GPressStartMenu || parent_vtable == Symbol::__vt__15GPressStartMenu;
		}
	}

	float NativeWideView::PlaceBriefingPiece(const u32 packet, const u32 end, const float place, const bool full_width, const Guest& guest)
	{
		Extent piece;
		for (u32 glyph = packet + PacketGlyphs; glyph < end; glyph += GlyphSize)
		{
			std::array<s16, 4> box{};
			if (Read(guest, glyph, &box))
				piece.Add(place + box[0] / GlyphUnit, place + box[2] / GlyphUnit);
		}
		if (!full_width)
		{
			// The page is moved by its window, as one.
			m_briefing_text.Add(piece.least, piece.most);
			return 0.0f;
		}
		// The loading sign. It is never wiped but by the line's ground, so it is right from the first.
		if (piece.most - piece.least > WidestLetter)
			return BriefingSpread(piece, Narrowing());
		m_briefing_line.Add(piece.least, piece.most);
		return BriefingSpread(m_last_briefing_line, Narrowing());
	}

	void NativeWideView::NarrowSprites(const u32 packet, const u32 end, const Guest& guest)
	{
		const float narrowing = Narrowing();
		u32 window = 0;
		float origin_x = 0.0f;
		float origin_z = 0.0f;
		float letter_x = 0.0f;
		Viewport viewport{};
		if (narrowing == 1.0f || end <= packet + PacketGlyphs || end > packet + PacketGlyphs + MaxGlyphs * GlyphSize ||
			!Read(guest, packet + PacketWindow, &window) || window >= WindowSlots || !Read(guest, packet + PacketOriginX, &origin_x) ||
			!Read(guest, packet + PacketOriginZ, &origin_z) || !Read(guest, packet + PacketLetterX, &letter_x) ||
			!ReadViewport(guest, window, &viewport))
		{
			return;
		}
		const bool in_world = IsWorldWindow(window);
		const bool has_origin = origin_x != 0.0f || origin_z != NoOriginZ;
		if (!in_world && !m_cursor)
		{
			// VU1 adds the window's left edge.
			const float left = viewport.centre_x - viewport.half_width;
			// A message alone, as that of a load that failed, is no part of the HUD, whose loose pieces go to the nearer edge.
			float spread = IsWholeFrame(guest) ? SpreadOf(m_anchors.SideOf(m_node), left + origin_x + letter_x) : 0.0f;
			if (m_briefing_picture)
				spread = Spread(HudAnchors::Side::Left, narrowing);
			else if (InBriefing(guest))
				spread = PlaceBriefingPiece(packet, end, left + origin_x + letter_x, viewport.FullWidth(), guest);
			letter_x = letter_x * narrowing + spread;
			if (ReadAcross(guest, window, viewport).has_value())
				letter_x += ToFrame(left, narrowing) - left;
			Write(guest, packet + PacketOriginX, origin_x * narrowing);
		}
		else if (in_world && has_origin)
		{
			// In the world's windows a sprite without an origin, as a selection ring, is at its place already.
			letter_x *= narrowing;
		}
		Write(guest, packet + PacketLetterX, letter_x);
		for (u32 glyph = packet + PacketGlyphs; glyph < end; glyph += GlyphSize)
		{
			// Left, top, right, bottom.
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
		u32 own_matrix = 0;
		u32 count = 0;
		u32 window = 0;
		u32 caller = 0;
		Viewport viewport{};
		if (narrowing == 1.0f || !Read(guest, Symbol::gSFXTransform, &own_matrix) ||
			!Read(guest, ShapeVertexCount, &count) || count == 0 || count > MaxShapeVertices ||
			!Read(guest, Placement::CurrentWindowAddress, &window) || window >= WindowSlots ||
			!Read(guest, stack + ShapeCallerOffset, &caller) || !ReadViewport(guest, window, &viewport))
		{
			return;
		}
		if (own_matrix != 0)
		{
			if (!IsWorldWindow(window))
				NarrowMatrix(guest, ShapeMatrix, window, viewport, std::nullopt);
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
		const bool in_picture = m_cursor || window == 0 || (window == ModelWindow && viewport.FullWidth()) ||
		                        Inside(caller, Symbol::Render__12CRendEllipseFP7CRender, Symbol::Render__12CRendEllipseFP7CRender_size);
		// The quads that clear a layer belong to no node.
		const bool layer = Inside(caller, Symbol::BeginLayer__8CRendAPIFi, Symbol::BeginLayer__8CRendAPIFi_size);
		if (whole || (in_picture && !layer))
			return;
		if (layer && !viewport.FullWidth() && InBriefing(guest))
		{
			// The ground its text is drawn on: all that the picture leaves.
			const float edge = BriefingPicture * narrowing;
			for (u32 index = 0; index < count; index++)
			{
				const u32 vertex = ShapeVertices + index * ShapeVertexSize;
				float x = 0.0f;
				if (Read(guest, vertex, &x))
					Write(guest, vertex, edge + (x - least) / (most - least) * (FrameWidth - edge));
			}
			return;
		}
		const float spread = SpreadOf(layer ? std::nullopt : m_anchors.SideOf(m_node), (least + most) * 0.5f);
		for (u32 index = 0; index < count; index++)
		{
			const u32 vertex = ShapeVertices + index * ShapeVertexSize;
			float x = 0.0f;
			if (Read(guest, vertex, &x))
				Write(guest, vertex, ToFrame(x, narrowing) + spread);
		}
	}

	void NativeWideView::NarrowMesh(const u32 submesh, const u32 stack, const Guest& guest)
	{
		u32 window = 0;
		Viewport viewport{};
		if ((Narrowing() == 1.0f && m_split.empty()) || !Read(guest, Placement::CurrentWindowAddress, &window) ||
			window >= WindowSlots || IsWorldWindow(window) || !ReadViewport(guest, window, &viewport))
		{
			return;
		}
		NarrowMatrix(guest, stack + MeshMatrix, window, viewport, submesh);
	}

	// A picture's matrix, so that it lands narrower. Its window's own is sent once for the whole frame.
	void NativeWideView::NarrowMatrix(const Guest& guest, const u32 address, const u32 window, const Viewport& viewport, const std::optional<u32> submesh) const
	{
		const std::optional<std::array<float, 2>> across = ReadAcross(guest, window, viewport);
		std::array<float, 16> matrix{};
		if (!across.has_value() || !Read(guest, address, &matrix))
			return;
		const auto [scale, offset] = *across;
		const float narrowing = Narrowing();
		const std::optional<HudAnchors::Side> side = m_anchors.SideOf(m_node);
		float spread = SpreadOf(side, offset + scale * matrix[12]);
		if (submesh.has_value() && InBriefing(guest))
		{
			const std::optional<Extent> ground = MeshExtent(guest, *submesh, scale * matrix[0], offset + scale * matrix[12]);
			if (ground.has_value() && ground->least >= BriefingPicture && ground->most > ground->least)
			{
				// It wipes the loading sign, wherever that and the line in its stead are now.
				const float edge = BriefingPicture * narrowing;
				const float stretch = (FrameWidth - edge) / (ground->most - ground->least);
				for (u32 row = 0; row < 4; row++)
					matrix[row * 4] *= stretch;
				matrix[12] += (edge + (offset - ground->least) * stretch - offset) / scale;
				Write(guest, address, matrix);
				return;
			}
		}
		if (submesh.has_value() && !m_anchors.Any() && !ShowsTitle())
		{
			const float larger = BackdropGrowth(guest, *submesh, scale * matrix[0], offset + scale * matrix[12]);
			std::array<float, 16> clip{};
			if (larger > 1.0f && Read(guest, Placement::WindowDataBase + window * Placement::WindowDataStride + WindowClip, &clip) && clip[5] != 0.0f)
			{
				// Around the frame's middle, which is 0 in clip space.
				for (u32 row = 0; row < 4; row++)
				{
					matrix[row * 4] *= narrowing * larger;
					matrix[row * 4 + 1] *= larger;
				}
				matrix[12] += (narrowing * larger - 1.0f) * (offset - Middle) / scale;
				matrix[13] += (larger - 1.0f) * clip[13] / clip[5];
				Write(guest, address, matrix);
				return;
			}
		}
		if (submesh.has_value() && !side.has_value() && (m_anchors.Any() || !m_split.empty()))
			spread = SpreadStrips(guest, *submesh, scale * matrix[0], offset + scale * matrix[12]);
		for (u32 row = 0; row < 4; row++)
			matrix[row * 4] *= narrowing;
		matrix[12] += (ToFrame(offset, narrowing) + spread - offset) / scale;
		Write(guest, address, matrix);
	}

	// How much larger a picture that covers the guest's whole frame has to be for the window; 1 for any other.
	float NativeWideView::BackdropGrowth(const Guest& guest, const u32 submesh, const float scale, const float offset) const
	{
		const std::optional<Extent> extent = MeshExtent(guest, submesh, scale, offset);
		if (!extent.has_value() || extent->least > BackdropMargin || extent->most < FrameWidth - BackdropMargin)
			return 1.0f;
		return std::max(1.0f, Middle / (Narrowing() * std::min(Middle - extent->least, extent->most - Middle)));
	}

	std::optional<NativeWideView::MeshBlock> NativeWideView::ReadBlock(const Guest& guest, const u32 address) const
	{
		MeshBlock block{.address = address};
		std::array<u16, 4> head{};
		float unit = 0.0f;
		if (!Read(guest, address, &head) || !Read(guest, address + BlockScale, &unit) || head[0] == 0 || head[0] > MaxMeshVertices)
			return std::nullopt;
		block.first_vertex = address + BlockPackets + head[2] + PacketHeader;
		block.next = head[3] == 0 ? 0 : address + BlockNext + head[3];
		block.vertices.resize(head[0]);
		if (!guest.read(block.first_vertex, block.vertices.data(), static_cast<u32>(block.vertices.size() * sizeof(block.vertices[0]))))
			return std::nullopt;
		const auto known = m_split.find(address);
		if (known != m_split.end())
		{
			if (known->second.written_unit == unit && known->second.written_first == block.vertices.front()[0] &&
				known->second.places.size() == block.vertices.size())
			{
				block.places = known->second.places;
				block.settled = known->second.narrowing == Narrowing() && known->second.spread == m_anchors.Any();
				block.split = true;
				return block;
			}
			// Another mesh was loaded there.
			m_split.erase(known);
		}
		for (const auto& vertex : block.vertices)
			block.places.push_back(vertex[0] / LargestPlace * unit);
		return block;
	}

	std::optional<NativeWideView::Extent> NativeWideView::MeshExtent(const Guest& guest, const u32 submesh, const float scale, const float offset) const
	{
		u32 frames = 0;
		u32 address = 0;
		if (!Read(guest, submesh + SubMeshFrames, &frames) || !Read(guest, frames, &address))
			return std::nullopt;
		Extent extent;
		for (size_t count = 0; address != 0; count++)
		{
			const std::optional<MeshBlock> block = count < MaxMeshBlocks ? ReadBlock(guest, address) : std::nullopt;
			if (!block.has_value())
				return std::nullopt;
			for (const float place : block->places)
				extent.Add(offset + scale * place, offset + scale * place);
			address = block->next;
		}
		return extent;
	}

	// A picture that belongs to no single place. A small one moves as a whole, and its spread is the answer; one of
	// several panels has each of its triangle strips moved within its vertices, and gets no spread of its own.
	float NativeWideView::SpreadStrips(const Guest& guest, const u32 submesh, const float scale, const float offset) const
	{
		u32 frames = 0;
		u32 address = 0;
		if (scale == 0.0f || !Read(guest, submesh + SubMeshFrames, &frames) || !Read(guest, frames, &address))
			return 0.0f;
		const auto flat = [&](const float place) { return offset + scale * place; };
		std::vector<MeshBlock> blocks;
		float least = std::numeric_limits<float>::infinity();
		float most = -least;
		bool split = false;
		while (address != 0)
		{
			std::optional<MeshBlock> block = blocks.size() < MaxMeshBlocks ? ReadBlock(guest, address) : std::nullopt;
			if (!block.has_value())
				return 0.0f;
			for (const float place : block->places)
			{
				least = std::min(least, flat(place));
				most = std::max(most, flat(place));
			}
			split |= block->split;
			address = block->next;
			blocks.push_back(std::move(*block));
		}
		if (most - least < FrameWidth * 0.5f && !split)
			return SpreadOf(std::nullopt, (least + most) * 0.5f);
		for (MeshBlock& block : blocks)
		{
			if (!block.settled)
				SpreadBlock(guest, block, scale, offset);
		}
		return 0.0f;
	}

	void NativeWideView::SpreadBlock(const Guest& guest, MeshBlock& block, const float scale, const float offset) const
	{
		const float narrowing = Narrowing();
		std::vector<float> moved = block.places;
		// A strip starts with two vertices that end no triangle. After a single one it goes on.
		const auto ends_none = [&](const size_t index) { return index < moved.size() && (block.vertices[index][3] & 1) == 0; };
		for (size_t start = 0; start < moved.size();)
		{
			size_t end = start + 2;
			while (end < moved.size() && !(ends_none(end) && ends_none(end + 1)))
				end++;
			end = std::min(end, moved.size());
			const auto [left, right] = std::ranges::minmax(std::span(block.places).subspan(start, end - start));
			const float shift = SpreadOf(std::nullopt, offset + scale * (left + right) * 0.5f) / narrowing / scale;
			for (size_t index = start; index < end; index++)
				moved[index] += shift;
			start = end;
		}
		float widest = 0.0f;
		for (const float place : moved)
			widest = std::max(widest, std::abs(place));
		if (widest == 0.0f)
			return;
		for (size_t index = 0; index < moved.size(); index++)
		{
			block.vertices[index][0] = static_cast<s16>(std::lround(moved[index] / widest * LargestPlace));
			Write(guest, block.first_vertex + static_cast<u32>(index * sizeof(block.vertices[0])), block.vertices[index][0]);
		}
		Write(guest, block.address + BlockScale, widest);
		m_split[block.address] = {std::move(block.places), widest, block.vertices.front()[0], narrowing, m_anchors.Any()};
	}

	NativeWideView& NativeWideView::Process()
	{
		static NativeWideView s_process_view;
		return s_process_view;
	}
} // namespace AVPE
