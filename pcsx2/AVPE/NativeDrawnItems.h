// Where each AVP:E menu item was drawn. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"

#include "common/Pcsx2Defs.h"

#include <functional>
#include <mutex>
#include <span>
#include <vector>

namespace AVPE
{
	// Menu and HUD items never enter the guest's pick list as a whole, so the mouse finds
	// them here: the framebuffer rectangle covered by an item's picture and its label in
	// the last finished frame. Observes on the EE thread; the rest is for any thread.
	class NativeDrawnItems final
	{
	public:
		// CzFont::Render before it hands its letters over: $a1 is the CRender node, $v1 the
		// font, $a3 the text's place, projected to framebuffer pixels by its window, or 0 for
		// the corner, and [$sp+0x50, $t9) the letters, in pixels from there.
		static inline constexpr u32 TextLettersPc = Symbol::CzFont_Render_letters;
		static inline constexpr u32 LettersStackOffset = 0x50;
		static inline constexpr u32 LetterStride = 0x18;
		static inline constexpr u32 LetterXOffset = 0x04;
		static inline constexpr u32 MaxLetters = 1024;
		static inline constexpr u32 FontGlyphsOffset = 0x20;
		// A GMenuItem embeds the CRender nodes of its picture and of its label.
		static inline constexpr u32 PictureNodeOffset = 0x70;
		static inline constexpr u32 LabelNodeOffset = 0x1D0;
		// The frame of the focused item is a node of its own, made when first focused.
		static inline constexpr u32 FocusFramePointerOffset = 0x23C;
		static inline constexpr size_t MaxParts = 1024;

		using GuestReader = bool (*)(u32 address, void* destination, u32 size);

		struct Rect
		{
			float left = 0.0f;
			float top = 0.0f;
			float right = 0.0f;
			float bottom = 0.0f;
		};

		// One picture or label of a frame, by its CRender node.
		struct Part
		{
			u32 node = 0;
			Rect rect;
		};

		// A mesh's rectangle as the guest computed it, before the frame's draw offset.
		void ObservePicture(u32 node, u32 window, const Rect& rect);
		struct Text
		{
			u32 font = 0;
			u32 origin = 0;
			u32 letters = 0;
			u32 letters_end = 0;
		};
		void ObserveLabel(u32 node, const Text& text, GuestReader read);
		// Each letter's picture, before the frame's draw offset, and the window it is drawn in.
		static bool ReadLetterRects(const Text& text, GuestReader read, u32* window, std::vector<Rect>* rects);
		void FinishFrame(GuestReader read);
		void Reset();

		std::vector<Part> Capture() const;

		// The one of `items` drawn at a point normalized to the presented image; the
		// smallest wins. 0 when there is none.
		u32 ItemAt(std::span<const u32> items, float normalized_x, float normalized_y) const;

		static NativeDrawnItems& Process();

	private:
		struct Pending
		{
			Part part;
			u32 window;
		};

		std::vector<Pending> m_pending;
		mutable std::mutex m_mutex;
		std::vector<Part> m_parts;
		float m_width = 0.0f;
		float m_height = 0.0f;
	};
} // namespace AVPE
