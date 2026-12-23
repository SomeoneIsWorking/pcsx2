// PC keys for the stances AVP:E's order card shows around a picture of the d-pad. Fork-local.

#pragma once

#include "AVPE/NativeDrawnItems.h"
#include "AVPE/NativePromptKeys.h"
#include "AVPE/NativePromptOverlay.h"

#include <span>

namespace AVPE::NativeStanceKeys
{
	using GuestReader = bool (*)(u32 address, void* destination, u32 size);

	// While the order card is up, hides the d-pad behind the four stances' key caps, each on
	// the side of its label, the one in force lit. `parts` are the frame's drawn items.
	void Add(std::span<const NativeDrawnItems::Part> parts, GuestReader read, NativePromptKeys* keys, PromptFrame* frame);
} // namespace AVPE::NativeStanceKeys
