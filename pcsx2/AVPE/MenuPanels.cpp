// The game's flat menu panels, drawn at the window's resolution. Fork-local.

#include "AVPE/MenuPanels.h"

#include "AVPE/NativePromptPlacement.h"
#include "AVPE/SvgArt.h"
#include "MTGS.h"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <utility>

#ifndef XXH_versionNumber
#define XXH_STATIC_LINKING_ONLY 1
#define XXH_INLINE_ALL 1
#include "xxhash.h"
#endif

namespace AVPE
{
	namespace
	{
		using Placement = NativePromptPlacement;
		using Colour = std::array<float, 3>;

		// CRCs of the materials' names: what can be chosen, and what cannot.
		constexpr u32 GroundMaterial = 0x195241D4;
		constexpr u32 BarredGroundMaterial = 0x890E24F0;
		constexpr u32 RimMaterial = 0x00BB424C;
		constexpr u32 BarredRimMaterial = 0xC42D73A2;
		constexpr u32 FocusMaterial = 0x7CF11D5F;

		constexpr u32 WindowSlots = 8;
		constexpr u32 SlotScale = 0x40;

		constexpr u32 MeshMatrix = 0x160;
		// A submesh's material: the number is in the upper half of the first word.
		constexpr u32 SubMeshMaterial = 0x04;
		constexpr u32 MaterialTable = 0x04;
		constexpr u32 MaterialSize = 0x5C;
		constexpr u32 MaterialTexture = 0x04;
		constexpr u32 MaterialEmissive = 0x18;
		constexpr u32 MaterialDiffuse = 0x24;
		constexpr u32 MaterialAlpha = 0x3C;
		// A chain of blocks, as in NativeWideView.
		constexpr u32 SubMeshFrameCount = 0x08;
		constexpr u32 SubMeshFrames = 0x10;
		// Of the way from one animation frame to the next.
		constexpr float PoseSteps = 8.0f;
		constexpr u32 BlockPackets = 0x04;
		constexpr u32 BlockNext = 0x06;
		constexpr u32 BlockScale = 0x08;
		constexpr u32 PacketHeader = 0x10;
		constexpr u32 MaxVertices = 256;
		constexpr size_t MaxBlocks = 32;
		constexpr size_t MaxOutlines = 128;
		constexpr float LargestPlace = 32767.0f;

		// A panel's ground.
		constexpr float GroundLight = 0.24f;
		constexpr float GroundAlpha = 0.86f;

		constexpr float ChosenGround = 0.7f;
		constexpr float NarrowestButton = 30.0f;
		constexpr float TallestButton = 60.0f;

		template <typename T>
		bool Read(const MenuPanels::Guest& guest, const u32 address, T* const value)
		{
			return guest.read(address, value, sizeof(T));
		}

		// x, y, z, then the texture's u, whose lowest bit says that the vertex ends a triangle.
		using Raw = std::array<s16, 8>;
		struct Block
		{
			std::array<float, 2> unit{};
			std::vector<Raw> vertices;
		};

		// One animation frame of a mesh: `pointer` is where its address stands.
		bool ReadBlocks(const u32 pointer, const MenuPanels::Guest& guest, std::vector<Block>* const blocks)
		{
			u32 address = 0;
			if (!Read(guest, pointer, &address))
				return false;
			while (address != 0)
			{
				std::array<u16, 4> head{};
				Block block;
				if (blocks->size() == MaxBlocks || !Read(guest, address, &head) || head[0] == 0 || head[0] > MaxVertices || !Read(guest, address + BlockScale, &block.unit))
					return false;
				block.vertices.resize(head[0]);
				if (!guest.read(address + BlockPackets + head[2] + PacketHeader, block.vertices.data(), static_cast<u32>(block.vertices.size() * sizeof(Raw))))
					return false;
				address = head[3] == 0 ? 0 : address + BlockNext + head[3];
				blocks->push_back(std::move(block));
			}
			return true;
		}

		std::optional<MenuPanels::Kind> KindOf(const u32 material)
		{
			switch (material)
			{
				case GroundMaterial:
				case BarredGroundMaterial:
					return MenuPanels::Kind::Ground;
				case RimMaterial:
				case BarredRimMaterial:
					return MenuPanels::Kind::Rim;
				case FocusMaterial:
					return MenuPanels::Kind::Focus;
				default:
					return std::nullopt;
			}
		}

		// As bright as `light` in its strongest part.
		Colour Lit(const Colour& colour, const float light)
		{
			const float strongest = std::max(std::ranges::max(colour), 1.0f / 255.0f);
			return {colour[0] / strongest * light, colour[1] / strongest * light, colour[2] / strongest * light};
		}

		Colour TowardsWhite(const Colour& colour, const float share)
		{
			return {std::lerp(colour[0], 1.0f, share), std::lerp(colour[1], 1.0f, share), std::lerp(colour[2], 1.0f, share)};
		}

		ImU32 Tint(const Colour& colour) { return ImGui::ColorConvertFloat4ToU32({colour[0], colour[1], colour[2], 1.0f}); }

		// `x`, `y`: where the shape's origin is, in whole pixels.
		void DrawPart(ImDrawList* const draw, const u64 id, const PanelShape& shape, const PanelShape::Part part, const PanelShape::Scale scale, const float x, const float y, const ImU32 tint)
		{
			const SvgArt::Placed* const drawn = SvgArt::Process().Make(fmt::format("{:016x}-{}-{:.4f}-{:.4f}", id, static_cast<int>(part), scale.x, scale.y),
				[&] { return shape.Draw(part, scale); });
			if (drawn == nullptr)
				return;
			const ImVec2 from(x + static_cast<float>(drawn->left), y + static_cast<float>(drawn->top));
			draw->AddImage(drawn->picture.texture, from, {from.x + static_cast<float>(drawn->picture.width), from.y + static_cast<float>(drawn->picture.height)}, {0.0f, 0.0f}, {1.0f, 1.0f}, tint);
		}

		void DrawGround(ImDrawList* const draw, const u64 id, const PanelShape& shape, const PanelShape::Scale scale, const float x, const float y, const Colour& colour, const bool chosen, const bool whole)
		{
			using Part = PanelShape::Part;
			if (chosen || whole)
				DrawPart(draw, id, shape, Part::Body, scale, x, y, Tint(chosen ? Lit(TowardsWhite(Lit(colour, 1.0f), 0.22f), 0.68f) : Lit(colour, GroundLight * 1.5f)));
			DrawPart(draw, id, shape, chosen ? Part::ChosenSheen : Part::Sheen, scale, x, y, chosen ? IM_COL32_WHITE : Tint(TowardsWhite(Lit(colour, 1.0f), 0.45f)));
		}

		void DrawRim(ImDrawList* const draw, const u64 id, const PanelShape& shape, const PanelShape::Scale scale, const float x, const float y, const Colour& colour, const bool chosen)
		{
			using Part = PanelShape::Part;
			DrawPart(draw, id, shape, chosen ? Part::ChosenRim : Part::Rim, scale, x, y, Tint(TowardsWhite(colour, chosen ? 0.55f : 0.08f)));
		}
	} // namespace

	MenuPanels::MenuPanels(Publisher publisher)
		: m_publisher(std::move(publisher))
	{
	}

	std::shared_ptr<const MenuPanels::Outline> MenuPanels::ReadOutline(const u32 submesh, const float pose, const Guest& guest)
	{
		u32 frames = 0;
		s16 count = 0;
		if (!Read(guest, submesh + SubMeshFrames, &frames) || !Read(guest, submesh + SubMeshFrameCount, &count) || count < 1 || !std::isfinite(pose))
			return nullptr;
		const float last = static_cast<float>(count - 1);
		const float steps = std::round(std::clamp(pose, 0.0f, last) * PoseSteps);
		const u32 frame = static_cast<u32>(steps / PoseSteps);
		const float share = steps / PoseSteps - static_cast<float>(frame);
		std::vector<Block> blocks;
		std::vector<Block> next;
		if (!ReadBlocks(frames + frame * 4, guest, &blocks) || (share > 0.0f && !ReadBlocks(frames + frame * 4 + 4, guest, &next)))
			return nullptr;
		u64 id = XXH3_64bits(&share, sizeof(share));
		for (const std::vector<Block>* const read : {&blocks, &next})
		{
			for (const Block& block : *read)
			{
				id = XXH3_64bits_withSeed(block.unit.data(), sizeof(block.unit), id);
				id = XXH3_64bits_withSeed(block.vertices.data(), block.vertices.size() * sizeof(Raw), id);
			}
		}
		if (m_outlines.size() > MaxOutlines)
			m_outlines.clear();
		std::shared_ptr<const Outline>& known = m_outlines[id];
		if (known == nullptr)
		{
			const auto place = [](const Block& block, const size_t index) {
				const Raw& raw = block.vertices[index];
				return PanelShape::Point{raw[0] / LargestPlace * block.unit[0], raw[1] / LargestPlace * block.unit[1]};
			};
			std::vector<PanelShape::Vertex> vertices;
			for (size_t part = 0; part < blocks.size(); part++)
			{
				const Block& block = blocks[part];
				const bool blended = part < next.size() && next[part].vertices.size() == block.vertices.size();
				for (size_t index = 0; index < block.vertices.size(); index++)
				{
					PanelShape::Point at = place(block, index);
					if (blended)
					{
						const PanelShape::Point to = place(next[part], index);
						at = {std::lerp(at.x, to.x, share), std::lerp(at.y, to.y, share)};
					}
					// No strip goes on from one block to the next.
					vertices.push_back({at, index >= 2 && (block.vertices[index][3] & 1) != 0});
				}
			}
			known = std::make_shared<const Outline>(Outline{id, PanelShape::Of(vertices)});
		}
		return known;
	}

	// The game's own colour of a ground.
	std::array<float, 3> MenuPanels::Darken(const u32 material, const Guest& guest)
	{
		Colour colour{};
		if (!Read(guest, material + MaterialDiffuse, &colour))
			return colour;
		Material& known = m_materials[material];
		if (known.written != colour)
		{
			known = {.colour = colour, .written = Lit(colour, GroundLight)};
			guest.write(material + MaterialEmissive, known.written.data(), sizeof(known.written));
			guest.write(material + MaterialDiffuse, known.written.data(), sizeof(known.written));
			guest.write(material + MaterialAlpha, &GroundAlpha, sizeof(GroundAlpha));
		}
		return known.colour;
	}

	void MenuPanels::Take(const u32 submesh, const float pose, const u32 stack, const Guest& guest)
	{
		u32 owner = 0;
		u32 number = 0;
		u32 table = 0;
		u32 name = 0;
		if (!Read(guest, submesh + SubMeshMaterial, &owner) || !Read(guest, owner, &number) || !Read(guest, owner + MaterialTable, &table))
			return;
		const u32 material = table + (number >> 16) * MaterialSize;
		if (!Read(guest, material, &name))
			return;
		const std::optional<Kind> kind = KindOf(name);
		u32 texture = 0;
		u32 window = 0;
		std::array<float, 16> mesh{};
		std::array<float, 16> view{};
		if (!kind.has_value() || !Read(guest, material + MaterialTexture, &texture) || texture != 0 || !Read(guest, Placement::CurrentWindowAddress, &window) ||
			window == 0 || window >= WindowSlots || window == Placement::ScissorWindow || !Read(guest, stack + MeshMatrix, &mesh) ||
			!Read(guest, Placement::WindowDataBase + window * Placement::WindowDataStride + Placement::WindowProjectionOffset, &view))
		{
			return;
		}
		// Only what lies flat and straight in a window that looks at it straight.
		const auto none = [](const std::array<float, 16>& matrix, const std::initializer_list<size_t> parts) {
			return std::ranges::all_of(parts, [&](const size_t part) { return std::abs(matrix[part]) < 0.0001f; });
		};
		if (!none(mesh, {1, 2, 3, 4, 6, 7, 11}) || !none(view, {1, 3, 4, 7, 8, 9, 11}) || mesh[0] == 0.0f || mesh[5] == 0.0f || mesh[15] != 1.0f || view[15] != 1.0f)
			return;
		Taken taken{.window = window};
		taken.panel.kind = *kind;
		taken.panel.outline = ReadOutline(submesh, pose, guest);
		if (taken.panel.outline == nullptr || taken.panel.outline->shape.loops.empty())
			return;
		if (*kind == Kind::Ground)
			taken.panel.colour = Darken(material, guest);
		else if (!Read(guest, material + MaterialDiffuse, &taken.panel.colour))
			return;
		taken.panel.scale = {mesh[0] * view[0], mesh[5] * view[5]};
		taken.panel.place = {mesh[12] * view[0] + view[12], mesh[13] * view[5] + view[13]};
		const auto same = std::ranges::find_if(m_taken, [&](const Taken& other) {
			return other.panel.outline == taken.panel.outline && other.panel.kind == taken.panel.kind && other.panel.place.x == taken.panel.place.x && other.panel.place.y == taken.panel.place.y;
		});
		if (same != m_taken.end())
			same->panel.chosen = true;
		else
			m_taken.push_back(taken);
		if (*kind != Kind::Ground)
		{
			Hide(stack, guest);
		}
	}

	void MenuPanels::Hide(const u32 stack, const Guest& guest)
	{
		constexpr std::array<float, 12> Nothing{};
		guest.write(stack + MeshMatrix, Nothing.data(), sizeof(Nothing));
	}

	void MenuPanels::EndFrame(const Guest& guest)
	{
		Frame frame;
		frame.reserve(m_taken.size());
		for (Taken& taken : m_taken)
		{
			const u32 slot = Placement::ViewportDataBase + taken.window * Placement::ViewportDataStride;
			const u32 data = Placement::WindowDataBase + taken.window * Placement::WindowDataStride;
			std::array<float, 2> half{};
			std::array<float, 2> centre{};
			// Centre and half its size across, then the same down.
			std::array<float, 4> viewport{};
			if (!Read(guest, slot + SlotScale, &half) || !Read(guest, slot + Placement::SlotDrawOriginOffset, &centre) ||
				!Read(guest, data + Placement::WindowCentreXOffset, &viewport) || viewport[1] == 0.0f || viewport[3] == 0.0f)
			{
				continue;
			}
			const float across = std::abs(half[0] / viewport[1]);
			const float down = std::abs(half[1] / viewport[3]);
			PanelShape::Point& place = taken.panel.place;
			place.x = (place.x - viewport[0]) * across + centre[0] - (Placement::GsPrimitiveCentre - NativeWideView::FrameWidth * 0.5f);
			place.y = (place.y - viewport[2]) * down + centre[1] - (Placement::GsPrimitiveCentre - NativeWideView::FrameHeight * 0.5f);
			taken.panel.scale.x *= across;
			taken.panel.scale.y *= down;
			frame.push_back(std::move(taken.panel));
		}
		for (Panel& ground : frame)
		{
			// The answers of a question are drawn once, the chosen one on a brighter ground. So are windows, and marks in a list.
			const PanelShape::Point size = ground.outline->shape.Size();
			const bool answer = std::ranges::max(ground.colour) > ChosenGround && size.x > NarrowestButton && size.y < TallestButton;
			if (ground.kind != Kind::Ground || (!ground.chosen && !answer))
				continue;
			ground.chosen = true;
			for (Panel& rim : frame)
				rim.chosen |= rim.kind == Kind::Rim && rim.place.x == ground.place.x && rim.place.y == ground.place.y;
		}
		m_taken.clear();
		m_blank = frame.empty();
		m_publisher(std::move(frame));
	}

	void MenuPanels::Reset()
	{
		m_taken.clear();
		m_materials.clear();
		Clear();
	}

	void MenuPanels::Clear()
	{
		if (!std::exchange(m_blank, true))
			m_publisher({});
	}

	void MenuPanels::Render(const DisplayRect& display) const
	{
		const float across = (display.right - display.left) / NativeWideView::FrameWidth;
		const float down = (display.bottom - display.top) / NativeWideView::FrameHeight;
		if (m_shown.empty() || across <= 0.0f || down <= 0.0f)
			return;
		ImDrawList* const draw = ImGui::GetBackgroundDrawList();
		for (const Panel& panel : m_shown)
		{
			const PanelShape::Scale scale{panel.scale.x * across, panel.scale.y * down};
			const float x = std::round(display.left + panel.place.x * across);
			const float y = std::round(display.top + panel.place.y * down);
			if (panel.kind == Kind::Ground)
				DrawGround(draw, panel.outline->id, panel.outline->shape, scale, x, y, panel.colour, panel.chosen, false);
			else
				DrawRim(draw, panel.outline->id, panel.outline->shape, scale, x, y, panel.colour, panel.chosen || panel.kind == Kind::Focus);
		}
	}

	void MenuPanels::DrawBox(ImDrawList* const draw, const DisplayRect& place, const float scale, const ImU32 ground, const ImU32 rim, const bool chosen, const bool tab)
	{
		// A picture 720 high is this much finer than the game's.
		constexpr float Units = 720.0f / NativeWideView::FrameHeight;
		const float unit = scale * Units;
		const float width = std::round(place.right - place.left) / unit;
		const float height = std::round(place.bottom - place.top) / unit;
		if (width <= 0.0f || height <= 0.0f)
			return;
		const float corner = std::min(5.0f, height * 0.25f);
		const std::array<float, 5> measures{width, height, corner, unit, tab ? 1.0f : 0.0f};
		const u64 id = XXH3_64bits(measures.data(), sizeof(measures));
		const auto colour = [](const ImU32 packed) {
			const ImVec4 parts = ImGui::ColorConvertU32ToFloat4(packed);
			return Colour{parts.x, parts.y, parts.z};
		};
		const float x = std::round(place.left);
		const float y = std::round(place.top);
		DrawGround(draw, id, PanelShape::Box(width, height, corner, 0.0f, tab), {unit, unit}, x, y, colour(ground), chosen, true);
		DrawRim(draw, id, PanelShape::Box(width, height, corner, 3.0f, tab), {unit, unit}, x, y, colour(rim), chosen);
	}

	MenuPanels& MenuPanels::Process()
	{
		static MenuPanels s_process_panels([](Frame frame) {
			MTGS::RunOnGSThread([shown = std::move(frame)]() mutable { Process().Show(std::move(shown)); });
		});
		return s_process_panels;
	}
} // namespace AVPE
