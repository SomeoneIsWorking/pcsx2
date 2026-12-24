// The console's way to unpack is put back between two parts of a drawing list. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"

#include "common/Pcsx2Defs.h"

#include <functional>

namespace AVPE
{
	// A part of the ground's drawing is unpacked with gaps, and its last words end that. Where the next part needs a picture that
	// is not in the GS, CRendAPI::EndLayer writes the wait for it, GateTexture, over those very words. A model that follows is then
	// unpacked with gaps too, runs over the memory the VU's drawing is sent from, and the GS gets points for settings: triangles
	// all over, or no picture any more until the game is closed. The gate itself therefore ends the gaps.
	class TextureGate final
	{
	public:
		using WriteWord = std::function<void(u32 address, u32 word)>;

		// EE thread, before the first frame.
		static void Install(const WriteWord& write);

	private:
		// An empty word of the gate, after the program that draws the part before it was started.
		static inline constexpr u32 EmptyWord = Symbol::GateTexture + 0x24;
		// STCYCL with CL and WL 1.
		static inline constexpr u32 UnpackWithoutGaps = 0x01000101;
	};
} // namespace AVPE
