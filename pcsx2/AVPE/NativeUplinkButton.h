// A button for the Dropship Uplink on AVP:E's mission HUD. Fork-local.

#pragma once

#include "AVPE/NativeDrawnItems.h"
#include "AVPE/NativePromptOverlay.h"

#include <span>

namespace AVPE::NativeUplinkButton
{
	using GuestReader = bool (*)(u32 address, void* destination, u32 size);

	// The unit's menu shows a picture of the dropship above the credits while a Comm Tech is
	// selected, for the pad's R1. The order card, which this port keeps up instead, has none:
	// a button takes its place. `parts` are the frame's drawn items.
	void Add(std::span<const NativeDrawnItems::Part> parts, GuestReader read, PromptFrame* frame);
} // namespace AVPE::NativeUplinkButton
