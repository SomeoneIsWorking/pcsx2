// Draws the game's text at the window's resolution, in the game's letters. Fork-local.

#include "AVPE/SharpText.h"

#include "AVPE/GlyphTrace.h"
#include "AVPE/InputLayout.h"
#include "AVPE/NativePromptOverlay.h"
#include "AVPE/NativePromptPlacement.h"
#include "GS/Renderers/Common/GSDevice.h"
#include "AVPE/OverPicture.h"

#include <lucent/log.h>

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

		// The packet ProcessSprites makes.
		constexpr u32 PacketWindow = 0x10;
		constexpr u32 PacketOrigin = 0x2C;
		constexpr u32 PacketPlace = 0x3C;
		constexpr u32 PacketScale = 0x48;
		constexpr u32 PacketColour = 0x4C;
		constexpr u32 PacketQuads = 0x60;
		constexpr u32 QuadSize = 0x10;
		constexpr u32 MaxQuads = 64;
		constexpr float QuadUnit = 16.0f;
		// The lowest bit says whether more quads come; a half texel is added.
		constexpr int TexelUnit = 16;
		constexpr int HalfTexel = 8;
		constexpr float FullColour = 127.0f;
		// Of the sorting key: the sprite's texture.
		constexpr u32 KeyTexture = 0x0C;

		// CRendTexture, and what it holds.
		constexpr u32 TexturePicture = 0x04;
		constexpr u32 PicturePixels = 0x04;
		constexpr u32 PictureColours = 0x08;
		constexpr u32 PictureKind = 0x0C;
		constexpr u32 KindSizeMask = 7;
		constexpr u32 KindFormatShift = 3;
		constexpr u32 EightBitFormat = 2;
		constexpr size_t MaxSheets = 32;

		// CzFont: the glyph of every byte.
		constexpr u32 FontGlyphOf = 0x24;
		constexpr u8 NoGlyph = 0xFF;

		constexpr u32 SlotScale = 0x40;
		constexpr u32 WindowSlots = 8;

		// How far the tops of a line's letters are apart at most.
		constexpr float SameLine = 9.0f;
		// Half of the most.
		constexpr u32 InkAlpha = 0x40;
		// Between letters the names of the shoulder buttons are hard to read at the original's size.
		constexpr float ShoulderSize = 1.2f;

		// Of the capitals beside it.
		constexpr float CapHeight = 1.4f;
		constexpr float CapLabelHeight = 0.78f;

		constexpr int PageSize = 1024;
		constexpr size_t MaxPages = 24;
		constexpr int Phases = 4;

		template <typename T>
		bool Read(const SharpText::Guest& guest, const u32 address, T* const value)
		{
			return guest.read(address, value, sizeof(T));
		}
	} // namespace

	SharpText::SharpText(Publisher publisher)
		: m_publisher(std::move(publisher))
	{
	}

	std::shared_ptr<const SharpText::Sheet> SharpText::ReadSheet(const u32 texture, const Guest& guest)
	{
		u32 picture = 0;
		u32 pixels = 0;
		u32 colours = 0;
		u32 kind = 0;
		if (!Read(guest, texture + TexturePicture, &picture) || !Read(guest, picture + PicturePixels, &pixels) ||
			!Read(guest, picture + PictureColours, &colours) || !Read(guest, picture + PictureKind, &kind) || (kind >> KindFormatShift) != EightBitFormat)
		{
			return nullptr;
		}
		const int size = 2 << (kind & KindSizeMask);
		m_indices.resize(static_cast<size_t>(size) * static_cast<size_t>(size));
		std::array<u32, 256> palette{};
		if (!guest.read(pixels, m_indices.data(), static_cast<u32>(m_indices.size())) || !guest.read(colours, palette.data(), sizeof(palette)))
			return nullptr;
		const u64 id = XXH3_64bits_withSeed(m_indices.data(), m_indices.size(), XXH3_64bits(palette.data(), sizeof(palette)));
		std::shared_ptr<const Sheet>& known = m_sheets[id];
		if (known != nullptr)
			return known;
		auto sheet = std::make_shared<Sheet>();
		sheet->id = id;
		sheet->size = size;
		sheet->texels.resize(m_indices.size());
		for (size_t texel = 0; texel < m_indices.size(); texel++)
		{
			// The GS keeps a palette in blocks of 8 by 2.
			const u32 index = m_indices[texel];
			sheet->texels[texel] = palette[(index & 0xE7) | ((index & 0x08) << 1) | ((index & 0x10) >> 1)];
		}
		known = std::move(sheet);
		return known;
	}

	void SharpText::BeginText(const u32 first, const u32 end, const u32 font, const Guest& guest, std::vector<TextKeys::Key> keys)
	{
		m_first = first;
		m_end = end;
		m_keys = std::move(keys);
		for (const TextKeys::Key& key : m_keys)
			m_caps.push_back({.label = key.label});
		std::array<u8, PadButtons::Count> buttons{};
		m_buttons.reset();
		if (Read(guest, font + FontGlyphOf + PadButtons::FirstLetter, &buttons) && std::ranges::find(buttons, NoGlyph) == buttons.end())
			m_buttons = buttons;
	}

	void SharpText::TakeLetters(const u32 packet, const u32 end, const u32 element, const u32 key, const Guest& guest)
	{
		if (element < m_first || element >= m_end || end <= packet + PacketQuads || end > packet + PacketQuads + MaxQuads * QuadSize)
			return;
		u32 window = 0;
		u32 texture = 0;
		float scale = 0.0f;
		std::array<float, 2> origin{};
		std::array<float, 2> place{};
		std::array<float, 4> colour{};
		if (!Read(guest, packet + PacketWindow, &window) || window >= WindowSlots || window == Placement::ScissorWindow ||
			!Read(guest, packet + PacketScale, &scale) || scale != 1.0f || !Read(guest, packet + PacketOrigin, &origin) ||
			!Read(guest, packet + PacketPlace, &place) || !Read(guest, packet + PacketColour, &colour) || !Read(guest, key + KeyTexture, &texture))
		{
			return;
		}
		const auto [found, added] = m_frame_sheets.try_emplace(texture);
		if (added)
			found->second = ReadSheet(texture, guest);
		const std::shared_ptr<const Sheet>& sheet = found->second;
		if (sheet == nullptr)
			return;
		u16 glyph = 0;
		std::optional<PadButton> button;
		if (m_buttons.has_value() && Read(guest, element, &glyph))
		{
			if (const auto found_button = std::ranges::find(*m_buttons, glyph); found_button != m_buttons->end())
				button = static_cast<PadButton>(found_button - m_buttons->begin());
		}
		std::optional<size_t> cap;
		if (const auto key = std::ranges::find_if(m_keys, [element](const TextKeys::Key& name) { return element >= name.first && element < name.end; }); key != m_keys.end())
			cap = m_caps.size() - static_cast<size_t>(m_keys.end() - key);
		for (float& part : colour)
			part = std::clamp(part / FullColour, 0.0f, 1.0f);
		for (u32 address = packet + PacketQuads; address < end; address += QuadSize)
		{
			// Left, top, right and bottom on the screen, then in the sheet.
			std::array<s16, 8> quad{};
			if (!Read(guest, address, &quad))
				return;
			const auto texel = [](const s16 value) { return static_cast<s16>(((value & ~1) - HalfTexel) / TexelUnit); };
			const Box box{texel(quad[4]), texel(quad[5]), texel(quad[6]), texel(quad[7])};
			if (box.left < 0 || box.top < 0 || box.right > sheet->size || box.bottom > sheet->size || box.right <= box.left || box.bottom <= box.top)
				continue;
			m_taken.push_back({{sheet, box, origin[0] + place[0] + quad[0] / QuadUnit, origin[1] + place[1] + quad[1] / QuadUnit, colour, {}, button}, window, cap});
			constexpr std::array<s16, 4> Nothing{};
			guest.write(address, Nothing.data(), sizeof(Nothing));
		}
	}

	SharpText::Ink SharpText::InkOf(const Letter& letter)
	{
		Ink ink{letter.box.bottom, letter.box.top};
		for (int y = letter.box.top; y < letter.box.bottom; y++)
		{
			const auto row = letter.sheet->texels.begin() + static_cast<ptrdiff_t>(y) * letter.sheet->size;
			if (std::any_of(row + letter.box.left, row + letter.box.right, [](const u32 texel) { return (texel >> 24) >= InkAlpha; }))
				ink = {std::min(ink.first, y), y + 1};
		}
		// A blank has its box's middle.
		if (ink.first >= ink.end)
			ink = {letter.box.top, letter.box.bottom};
		return {ink.first - letter.box.top, ink.end - letter.box.top};
	}

	const SharpText::Letter* SharpText::HighestBeside(const size_t index) const
	{
		const Taken& middle = m_taken[index];
		const Letter* highest = middle.letter.button.has_value() ? nullptr : &middle.letter;
		const auto look = [&](const Taken& other) {
			if (other.window != middle.window || std::abs(other.letter.top - middle.letter.top) > SameLine)
				return false;
			if (!other.letter.button.has_value() && (highest == nullptr || other.letter.top < highest->top))
				highest = &other.letter;
			return true;
		};
		for (size_t before = index; before-- > 0 && look(m_taken[before]);)
			;
		for (size_t after = index + 1; after < m_taken.size() && look(m_taken[after]); after++)
			;
		return highest;
	}

	void SharpText::CentreButtons()
	{
		for (size_t index = 0; index < m_taken.size(); index++)
		{
			Taken& taken = m_taken[index];
			if (!taken.letter.button.has_value() && !taken.cap.has_value())
				continue;
			const Letter* const highest = HighestBeside(index);
			if (highest == nullptr)
				continue;
			const Ink ink = InkOf(*highest);
			const float middle = highest->top + static_cast<float>(ink.first + ink.end) * 0.5f;
			if (taken.letter.button.has_value())
			{
				taken.letter.top = middle - static_cast<float>(taken.letter.box.bottom - taken.letter.box.top) * 0.5f;
				continue;
			}
			KeyCap& cap = m_caps[*taken.cap];
			if (cap.ink > 0.0f)
				continue;
			// From its first letter, until its window's place is known.
			cap.middle = middle - taken.letter.top;
			cap.ink = static_cast<float>(ink.end - ink.first);
		}
	}

	void SharpText::EndFrame(const Guest& guest, const float narrowing)
	{
		Frame frame{.narrowing = narrowing};
		frame.letters.reserve(m_taken.size());
		CentreButtons();
		for (Taken& taken : m_taken)
		{
			const u32 slot = Placement::ViewportDataBase + taken.window * Placement::ViewportDataStride;
			std::array<float, 2> half{};
			std::array<float, 2> centre{};
			std::array<u16, 4> scissor{};
			if (!Read(guest, slot + SlotScale, &half) || !Read(guest, slot + Placement::SlotDrawOriginOffset, &centre) ||
				!Read(guest, Placement::ViewportDataBase + Placement::ScissorWindow * Placement::ViewportDataStride + taken.window * 8, &scissor))
			{
				continue;
			}
			// VU1 places a sprite from its window's corner.
			taken.letter.left += centre[0] - half[0] - (Placement::GsPrimitiveCentre - NativeWideView::FrameWidth * 0.5f);
			taken.letter.top += centre[1] - half[1] - (Placement::GsPrimitiveCentre - NativeWideView::FrameHeight * 0.5f);
			taken.letter.layer = taken.window;
			taken.letter.clip = {static_cast<float>(scissor[0]), static_cast<float>(scissor[2]), static_cast<float>(scissor[1]) + 1.0f, static_cast<float>(scissor[3]) + 1.0f};
			if (!taken.cap.has_value())
			{
				frame.letters.push_back(std::move(taken.letter));
				continue;
			}
			KeyCap& cap = m_caps[*taken.cap];
			const float right = taken.letter.left + static_cast<float>(taken.letter.box.right - taken.letter.box.left) * narrowing;
			const bool begun = cap.right > cap.left;
			cap.left = begun ? std::min(cap.left, taken.letter.left) : taken.letter.left;
			cap.right = begun ? std::max(cap.right, right) : right;
			if (!begun)
				cap.middle += taken.letter.top;
			cap.alpha = taken.letter.colour[3];
			cap.clip = taken.letter.clip;
			cap.layer = taken.window;
		}
		std::erase_if(m_caps, [](const KeyCap& cap) { return cap.right <= cap.left; });
		frame.caps = std::exchange(m_caps, {});
		m_keys.clear();
		m_taken.clear();
		m_frame_sheets.clear();
		m_first = 0;
		m_end = 0;
		if (m_sheets.size() > MaxSheets)
			m_sheets.clear();
		m_publisher(std::move(frame));
	}

	void SharpText::Reset()
	{
		m_taken.clear();
		m_keys.clear();
		m_caps.clear();
		m_frame_sheets.clear();
		m_first = 0;
		m_end = 0;
	}

	bool SharpText::Place(const int width, const int height, Glyph* const glyph)
	{
		if (width > PageSize || height > PageSize)
			return false;
		if (!m_pages.empty())
		{
			Page& page = m_pages.back();
			if (page.x + width > PageSize)
			{
				page.x = 0;
				page.y += page.row;
				page.row = 0;
			}
		}
		if (m_pages.empty() || m_pages.back().y + height > PageSize)
		{
			GSTexture* const texture = g_gs_device->CreateTexture(PageSize, PageSize, 1, GSTexture::Format::Color);
			if (texture == nullptr)
				return false;
			m_pages.push_back({.texture = texture, .id = reinterpret_cast<ImTextureID>(texture->GetNativeHandle())});
		}
		Page& page = m_pages.back();
		*glyph = {m_pages.size() - 1, page.x, page.y, width, height};
		page.x += width;
		page.row = std::max(page.row, height);
		return true;
	}

	const SharpText::Glyph* SharpText::Find(const Letter& letter, const int phase)
	{
		const auto [found, added] = m_glyphs.try_emplace({letter.sheet->id, letter.box, phase});
		Glyph& glyph = found->second;
		if (added)
		{
			const int width = letter.box.right - letter.box.left;
			const int height = letter.box.bottom - letter.box.top;
			std::vector<u32> texels;
			texels.reserve(static_cast<size_t>(width * height));
			for (int y = letter.box.top; y < letter.box.bottom; y++)
			{
				const auto row = letter.sheet->texels.begin() + y * letter.sheet->size;
				texels.insert(texels.end(), row + letter.box.left, row + letter.box.right);
			}
			const GlyphTrace::Picture picture = GlyphTrace::Draw(texels, width, height, m_scale_x, m_scale_y, static_cast<float>(phase) / Phases);
			if (!Place(picture.width, picture.height, &glyph) ||
				!m_pages[glyph.page].texture->Update(GSVector4i(glyph.x, glyph.y, glyph.x + glyph.width, glyph.y + glyph.height), picture.data.data(),
					picture.width * static_cast<int>(sizeof(u32))))
			{
				lucent::error("avpe-text", "a letter of {} by {} pixels cannot be shown", picture.width, picture.height);
				glyph = {};
			}
		}
		return glyph.width == 0 ? nullptr : &glyph;
	}

	void SharpText::Render(const DisplayRect& display)
	{
		if (m_shown.letters.empty() && m_shown.caps.empty())
			return;
		const float across = (display.right - display.left) / NativeWideView::FrameWidth;
		const float down = (display.bottom - display.top) / NativeWideView::FrameHeight;
		if (across <= 0.0f || down <= 0.0f)
			return;
		if (m_scale_x != across * m_shown.narrowing || m_scale_y != down || m_pages.size() > MaxPages)
			DropGlyphs();
		m_scale_x = across * m_shown.narrowing;
		m_scale_y = down;
		ImDrawList* const draw = ImGui::GetBackgroundDrawList();
		const PadFamily family = PadButtons::Family();
		for (const Letter& letter : m_shown.letters)
		{
			const int first = draw->VtxBuffer.Size;
			if (letter.button.has_value())
			{
				const bool shoulder = *letter.button >= PadButton::R1 && *letter.button <= PadButton::L2;
				const float width = static_cast<float>(letter.box.right - letter.box.left) * m_scale_x;
				const float height = static_cast<float>(letter.box.bottom - letter.box.top) * m_scale_y;
				const float more = shoulder ? (ShoulderSize - 1.0f) * 0.5f : 0.0f;
				const float left = display.left + letter.left * across - width * more;
				const float top = display.top + letter.top * down - height * more;
				draw->PushClipRect({display.left + letter.clip.left * across, display.top + letter.clip.top * down},
					{display.left + letter.clip.right * across, display.top + letter.clip.bottom * down}, true);
				PadButtons::Draw(draw, {left, top, left + width * (1.0f + 2.0f * more), top + height * (1.0f + 2.0f * more)},
					*letter.button, family, letter.colour[3]);
				draw->PopClipRect();
				letter.veil.Lay(draw, first);
				continue;
			}
			const float place = std::round((display.left + letter.left * across) * Phases);
			const float column = std::floor(place / Phases);
			const Glyph* const glyph = Find(letter, static_cast<int>(place - column * Phases));
			if (glyph == nullptr)
				continue;
			const float left = column - GlyphTrace::Margin;
			const float top = std::round(display.top + letter.top * down) - GlyphTrace::Margin;
			const DisplayRect whole{left, top, left + static_cast<float>(glyph->width), top + static_cast<float>(glyph->height)};
			// The margin of a letter at the frame's edge may be cut, never more of it than its window allows.
			const DisplayRect seen{std::max(whole.left, std::round(display.left + letter.clip.left * across)), std::max(whole.top, std::round(display.top + letter.clip.top * down)),
				std::min(whole.right, std::round(display.left + letter.clip.right * across)), std::min(whole.bottom, std::round(display.top + letter.clip.bottom * down))};
			if (seen.right <= seen.left || seen.bottom <= seen.top)
				continue;
			const auto sheet_x = [&](const float x) { return (static_cast<float>(glyph->x) + x - whole.left) / PageSize; };
			const auto sheet_y = [&](const float y) { return (static_cast<float>(glyph->y) + y - whole.top) / PageSize; };
			draw->AddImage(m_pages[glyph->page].id, {seen.left, seen.top}, {seen.right, seen.bottom}, {sheet_x(seen.left), sheet_y(seen.top)}, {sheet_x(seen.right), sheet_y(seen.bottom)},
				ImGui::ColorConvertFloat4ToU32({letter.colour[0], letter.colour[1], letter.colour[2], letter.colour[3]}));
			letter.veil.Lay(draw, first);
		}
		RenderCaps(draw, display, across, down);
	}

	void SharpText::RenderCaps(ImDrawList* const draw, const DisplayRect& display, const float across, const float down) const
	{
		const bool controller = InputLayout::Process().IsController();
		for (const KeyCap& cap : m_shown.caps)
		{
			const int first = draw->VtxBuffer.Size;
			const float height = cap.ink * CapHeight * down;
			const float centre = display.left + (cap.left + cap.right) * 0.5f * across;
			const float half = std::max(height, (cap.right - cap.left) * across + 2.0f * TextKeys::Padding * m_scale_x) * 0.5f;
			const float top = std::round(display.top + cap.middle * down - height * 0.5f);
			const DisplayRect place{centre - half, top, centre + half, top + height};
			draw->PushClipRect({display.left + cap.clip.left * across, display.top + cap.clip.top * down},
				{display.left + cap.clip.right * across, display.top + cap.clip.bottom * down}, true);
			if (controller)
				PadButtons::DrawStart(draw, place, PadButtons::Family(), cap.alpha);
			else
				NativePromptOverlay::DrawKeyCap(draw, place, cap.label, height * CapLabelHeight, cap.alpha);
			draw->PopClipRect();
			cap.veil.Lay(draw, first);
		}
	}

	void SharpText::DropGlyphs()
	{
		for (const Page& page : m_pages)
			g_gs_device->Recycle(page.texture);
		m_pages.clear();
		m_glyphs.clear();
	}

	void SharpText::Release()
	{
		DropGlyphs();
		m_shown = {};
	}

	SharpText& SharpText::Process()
	{
		static SharpText s_process_text([](Frame frame) { OverPicture::Process().Take(std::move(frame)); });
		return s_process_text;
	}
} // namespace AVPE
