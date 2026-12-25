// What the port draws over the game's picture, kept with the picture it belongs to. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/MenuPanels.h"
#include "AVPE/NativePromptOverlay.h"
#include "AVPE/NativeWideView.h"
#include "AVPE/SharpText.h"

#include <array>
#include <functional>
#include <memory>

namespace AVPE
{
	// The game has two pictures. As it ends a frame it shows the one it drew before and draws the new one into the other. Most
	// frames begin with a wiped picture; a few, as the loading sign's, are drawn over what is there. Its fades lie over all of it.
	class OverPicture final
	{
	public:
		using Guest = NativeWideView::Guest;

		// A colour the game lays over the whole picture; at a strength of 1 nothing else is seen.
		struct Veil
		{
			std::array<float, 3> colour{};
			float strength = 0.0f;

			// With another one on top.
			Veil Under(const Veil& other) const;
			ImU32 Over(ImU32 colour) const;
		};

		struct Frame
		{
			PromptFrame prompts;
			MenuPanels::Frame panels;
			SharpText::Frame text;
			// Our bar stands in a mission's pictures, and not over the briefing before them.
			bool bar = false;
			Veil veil;

			bool IsEmpty() const;
		};
		using Shown = std::shared_ptr<const Frame>;
		using Publisher = std::function<void(Shown)>;

		// CRendAPI's fade, and whether CRenderer's frame wipes the picture first.
		static inline constexpr u32 FadeOffset = 0x40;
		static inline constexpr u32 WholeFrameOffset = 0x58;
		static inline constexpr u32 LayerCountOffset = 0x7C;
		static inline constexpr u32 LayerPostEffectOffset = 0x34;
		// The game's scene fader uses it, and nothing of the game lies above it.
		static inline constexpr u32 TopLayer = 7;

		explicit OverPicture(Publisher publisher);

		// EE thread. What the frame that is ending has of each.
		void Take(PromptFrame prompts) { m_made.prompts = std::move(prompts); }
		void Take(MenuPanels::Frame panels) { m_made.panels = std::move(panels); }
		void Take(SharpText::Frame text) { m_made.text = std::move(text); }
		void TakeBar(bool shown) { m_made.bar = shown; }
		// The game shows its other picture now, and draws this frame.
		void EndFrame(const Guest& guest);
		// Both pictures are gone, or a film is shown in their place.
		void Clear();

		// GS thread.
		void Show(const Frame& frame);
		bool HasBar() const { return m_bar; }
		// Lays the game's fade over what is drawn from this vertex of the list on.
		void Cover(ImDrawList* draw, int first_vertex) const;

		static OverPicture& Process();

	private:
		static Veil ReadVeil(const Guest& guest, bool whole);

		Publisher m_publisher;
		Frame m_made;
		// What belongs to the picture drawn last, and to the one before, which the next frame is drawn into.
		Shown m_last;
		Shown m_before;
		bool m_blank = true;
		// GS thread.
		Veil m_veil;
		bool m_bar = false;
	};
} // namespace AVPE
