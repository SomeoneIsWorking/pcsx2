// Room for a key cap inside a line of AVP:E's text. Fork-local.

#include "AVPE/NativePromptGap.h"

#include "AVPE/GuestObjects.h"
#include "AVPE/NativeDrawnItems.h"
#include "AVPE/NativePromptPlacement.h"

#include "vtlb.h"

#include <algorithm>
#include <limits>
#include <optional>
#include <vector>

namespace AVPE
{
	NativePromptGap::Access NativePromptGap::Access::Guest()
	{
		return {
			.read = GuestObjects::ReadBytes,
			.write = [](const u32 address, const void* source, const u32 size) {
				return vtlb_memSafeWriteBytes(address, source, size);
			},
		};
	}

	void NativePromptGap::MakeRoom(const NativeDrawnItems::Text& text, const PromptFrame& frame,
		const float cap_width, const Access& access)
	{
		if (cap_width <= 0.0f || std::ranges::none_of(frame.prompts, [](const PromptRect& prompt) {
				return prompt.key.kind == PromptKey::Kind::Confirm;
			}))
		{
			return;
		}
		std::vector<NativeDrawnItems::Rect> rects;
		u32 window = 0;
		if (!NativeDrawnItems::ReadLetterRects(text, access.read, &window, &rects))
			return;
		const std::optional<NativePromptPlacement::DrawOffset> offset = NativePromptPlacement::ReadDrawOffset(
			window, frame.framebuffer_width, frame.framebuffer_height, access.read);
		if (!offset.has_value())
			return;

		for (const PromptRect& prompt : frame.prompts)
		{
			if (prompt.key.kind != PromptKey::Kind::Confirm)
				continue;
			const float centre = (prompt.left + prompt.right) * 0.5f - offset->x;
			const float middle = (prompt.top + prompt.bottom) * 0.5f - offset->y;
			float before = -std::numeric_limits<float>::infinity();
			float after = std::numeric_limits<float>::infinity();
			const auto on_line = [middle](const NativeDrawnItems::Rect& letter) {
				return letter.right > letter.left && middle >= letter.top && middle < letter.bottom;
			};
			for (const NativeDrawnItems::Rect& letter : rects)
			{
				if (!on_line(letter))
					continue;
				if ((letter.left + letter.right) * 0.5f < centre)
					before = std::max(before, letter.right);
				else
					after = std::min(after, letter.left);
			}
			// A cap beside its label has text on one side only and is left alone.
			const float half = cap_width * 0.5f + Padding;
			if (before == -std::numeric_limits<float>::infinity() || after == std::numeric_limits<float>::infinity())
				continue;
			const float back = std::max(before - (centre - half), 0.0f);
			const float forward = std::max(centre + half - after, 0.0f);
			for (size_t index = 0; index < rects.size(); index++)
			{
				if (!on_line(rects[index]))
					continue;
				const float shift = (rects[index].left + rects[index].right) * 0.5f < centre ? -back : forward;
				const u32 address = text.letters + static_cast<u32>(index) * NativeDrawnItems::LetterStride +
				                    NativeDrawnItems::LetterXOffset;
				float x = 0.0f;
				if (shift != 0.0f && access.read(address, &x, sizeof(x)))
				{
					x += shift;
					access.write(address, &x, sizeof(x));
				}
			}
		}
	}
} // namespace AVPE
