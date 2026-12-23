// Where each AVP:E menu item was drawn. Fork-local.

#include "AVPE/NativeDrawnItems.h"

#include "AVPE/NativePromptPlacement.h"
#include "AVPE/NativeWideView.h"

#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <optional>
#include <utility>

namespace AVPE
{
	namespace
	{
		NativeDrawnItems s_process_items;

		// A letter's place, u16 glyph, u16 flags, float x, y, from the text's start.
		struct Letter
		{
			u16 glyph;
			u16 flags;
			float x;
			float y;
		};

		// The start of a glyph record: where the letter's picture lies and its size, in 1/16 pixel.
		struct Glyph
		{
			s16 x;
			s16 y;
			s16 width;
			s16 height;
		};
		inline constexpr float GlyphUnit = 1.0f / 16.0f;
		inline constexpr u32 GlyphRecordSize = 16;

		template <typename T>
		bool Read(const NativeDrawnItems::GuestReader read, const u32 address, T* const value)
		{
			return read(address, value, sizeof(T));
		}

		void Extend(NativeDrawnItems::Rect* const rect, const float left, const float top, const float right,
			const float bottom)
		{
			rect->left = std::min(rect->left, left);
			rect->top = std::min(rect->top, top);
			rect->right = std::max(rect->right, right);
			rect->bottom = std::max(rect->bottom, bottom);
		}
	} // namespace

	void NativeDrawnItems::ObservePicture(const u32 node, const u32 window, const Rect& rect)
	{
		if (m_pending.size() < MaxParts)
			m_pending.push_back({{node, rect}, window});
	}

	bool NativeDrawnItems::ReadLetterRects(
		const Text& text, const GuestReader read, u32* const window, std::vector<Rect>* const rects)
	{
		const u32 count = (text.letters_end - text.letters) / LetterStride;
		u32 glyphs = 0;
		std::array<float, 2> start{};
		if (count == 0 || count > MaxLetters || !Read(read, NativePromptPlacement::CurrentWindowAddress, window) ||
			*window >= NativePromptPlacement::WindowCount || !Read(read, text.font + FontGlyphsOffset, &glyphs))
		{
			return false;
		}
		if (text.origin != 0)
		{
			const u32 projection_address = NativePromptPlacement::WindowDataBase +
			                               *window * NativePromptPlacement::WindowDataStride +
			                               NativePromptPlacement::WindowProjectionOffset;
			std::array<float, 3> place{};
			std::array<std::array<float, 4>, 4> projection{};
			if (!Read(read, text.origin, &place) || !Read(read, projection_address, &projection))
				return false;
			const auto project = [&place, &projection](const size_t axis) {
				return projection[0][axis] * place[0] + projection[1][axis] * place[1] +
				       projection[2][axis] * place[2] + projection[3][axis];
			};
			const float depth = project(3);
			if (depth <= 0.0f)
				return false;
			start = {project(0) / depth, project(1) / depth};
		}
		rects->reserve(count);
		for (u32 index = 0; index < count; index++)
		{
			Letter letter;
			Glyph glyph;
			if (!Read(read, text.letters + index * LetterStride, &letter) ||
				!Read(read, glyphs + (letter.glyph + 1) * GlyphRecordSize, &glyph))
			{
				return false;
			}
			const float left = start[0] + letter.x + glyph.x * GlyphUnit;
			const float top = start[1] + letter.y + glyph.y * GlyphUnit;
			rects->push_back({left, top, left + glyph.width * GlyphUnit, top + glyph.height * GlyphUnit});
		}
		return true;
	}

	void NativeDrawnItems::ObserveLabel(const u32 node, const Text& text, const GuestReader read)
	{
		u32 window = 0;
		std::vector<Rect> rects;
		if (m_pending.size() >= MaxParts || !ReadLetterRects(text, read, &window, &rects))
			return;
		Rect whole = rects.front();
		for (const Rect& rect : rects)
			Extend(&whole, rect.left, rect.top, rect.right, rect.bottom);
		m_pending.push_back({{node, whole}, window});
	}

	void NativeDrawnItems::FinishFrame(const GuestReader read)
	{
		std::vector<Part> parts;
		std::array<s32, 2> size{};
		if (Read(read, NativePromptPlacement::ResolutionWidthAddress, &size[0]) &&
			Read(read, NativePromptPlacement::ResolutionHeightAddress, &size[1]))
		{
			parts.reserve(m_pending.size());
			for (const Pending& pending : m_pending)
			{
				const std::optional<NativePromptPlacement::DrawOffset> offset = NativePromptPlacement::ReadDrawOffset(
					pending.window, static_cast<float>(size[0]), static_cast<float>(size[1]), read);
				if (!offset.has_value())
					continue;
				Part part = pending.part;
				const float across = offset->x + NativeWideView::Process().FlatSpread(part.node);
				part.rect.left += across;
				part.rect.right += across;
				part.rect.top += offset->y;
				part.rect.bottom += offset->y;
				parts.push_back(part);
			}
		}
		m_pending.clear();
		std::lock_guard lock(m_mutex);
		m_parts = std::move(parts);
		m_width = static_cast<float>(size[0]);
		m_height = static_cast<float>(size[1]);
	}

	void NativeDrawnItems::Reset()
	{
		m_pending.clear();
		std::lock_guard lock(m_mutex);
		m_parts.clear();
	}

	std::vector<NativeDrawnItems::Part> NativeDrawnItems::Capture() const
	{
		std::lock_guard lock(m_mutex);
		return m_parts;
	}

	u32 NativeDrawnItems::ItemAt(
		const std::span<const u32> items, const float normalized_x, const float normalized_y) const
	{
		std::lock_guard lock(m_mutex);
		const float x = normalized_x * m_width;
		const float y = normalized_y * m_height;
		for (const Part& part : m_parts)
		{
			lucent::debug("avpe-drawn-items", "{:.0f} {:.0f}: node {:08x} at {:.0f} {:.0f} to {:.0f} {:.0f}", x, y,
				part.node, part.rect.left, part.rect.top, part.rect.right, part.rect.bottom);
		}
		u32 found = 0;
		float smallest = std::numeric_limits<float>::infinity();
		for (const u32 item : items)
		{
			// A row's picture and label are one target, with the gap between them.
			std::optional<Rect> whole;
			for (const Part& part : m_parts)
			{
				if (part.node != item + PictureNodeOffset && part.node != item + LabelNodeOffset)
					continue;
				if (whole.has_value())
					Extend(&*whole, part.rect.left, part.rect.top, part.rect.right, part.rect.bottom);
				else
					whole = part.rect;
			}
			if (!whole.has_value() || x < whole->left || x >= whole->right || y < whole->top || y >= whole->bottom)
				continue;
			const float area = (whole->right - whole->left) * (whole->bottom - whole->top);
			if (area < smallest)
			{
				smallest = area;
				found = item;
			}
		}
		return found;
	}

	NativeDrawnItems& NativeDrawnItems::Process()
	{
		return s_process_items;
	}
} // namespace AVPE
