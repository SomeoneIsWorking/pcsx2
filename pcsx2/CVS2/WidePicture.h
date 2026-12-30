// The wide picture on the graphics side: what is drawn past the edges of the game's 640 columns. Fork-local.

#pragma once

#include "CVS2/WideFrame.h"
#include "GS/Renderers/Common/GSDevice.h"

#include <array>
#include <optional>

namespace CVS2
{
	// The chip's memory has no room for more columns, so a wide frame is drawn into textures of its own, in the place of the game's
	// frame buffer and depth buffer. A frame becomes wide with its first drawing marked so (WideFrame), and all after it follow.
	// GS thread, all of it.
	class WidePicture final
	{
	public:
		// A clear of the whole picture; what it leaves alone is empty.
		struct Clear
		{
			std::optional<u32> colour;
			std::optional<float> depth;
		};

		// What a drawing may touch, in the game's own columns: past both edges if it is marked and not cut to less.
		static GSVector4i Reach(u64 scissor, const GSVector4i& cut);

		// A drawing for the frame buffer at `base` begins. Whether it belongs in the wide picture.
		bool Begin(u32 base, u64 scissor);
		void Wipe(const Clear& clear);
		// The drawing goes to the wide picture instead of the game's buffers. `box` is its place in the game's columns.
		void Redirect(GSHWDrawConfig& drawing, float scale, u64 scissor, const GSVector4i& cut, const GSVector4& box);

		// The frame buffer at `base` is shown: its wide picture, or null when it has none.
		GSTexture* Show(u32 base);
		// Of the frame shown last: its columns in all, over the original's.
		float Widening() const { return static_cast<float>(WideFrame::Columns + 2 * m_shown_margin) / WideFrame::Columns; }
		int ShownMargin() const { return m_shown_margin; }

		void Release();

		static WidePicture& Process();

	private:
		struct Frame
		{
			u32 base = 0;
			int margin = 0;
			bool used = false;
			bool shown = false;
			// Its first drawing is still to come.
			bool fresh = false;
			u32 colour = 0;
			GSTexture* texture = nullptr;
		};

		Frame& Find(u32 base);
		// Textures of that size, or false.
		bool Provide(Frame& frame, const GSVector2i& size);

		// The game shows one while it draws the other.
		std::array<Frame, 2> m_frames;
		Frame* m_drawn = nullptr;
		GSTexture* m_depth = nullptr;
		int m_shown_margin = 0;
	};
} // namespace CVS2
