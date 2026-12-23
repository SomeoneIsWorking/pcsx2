// Room for a key cap inside a line of AVP:E's text. Fork-local.

#pragma once

#include "AVPE/NativeDrawnItems.h"
#include "AVPE/NativePromptOverlay.h"

namespace AVPE
{
	// "Press      To Continue" leaves a gap as wide as a pad button. A key cap is wider, so the
	// letters on each side of a confirm prompt move apart before the guest draws them.
	class NativePromptGap final
	{
	public:
		struct Access
		{
			bool (*read)(u32 address, void* destination, u32 size);
			bool (*write)(u32 address, const void* source, u32 size);

			static Access Guest();
		};

		// The space kept between the cap and the nearest letter, in framebuffer pixels.
		static inline constexpr float Padding = 4.0f;

		// `frame` is the last finished one.
		static void MakeRoom(
			const NativeDrawnItems::Text& text, const PromptFrame& frame, float cap_width, const Access& access);
	};
} // namespace AVPE
