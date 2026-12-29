// What the port draws over the game's picture, kept with the picture it belongs to. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/MenuPanels.h"
#include "AVPE/NativePromptOverlay.h"
#include "AVPE/NativePromptPlacement.h"
#include "AVPE/NativeWideView.h"
#include "AVPE/SharpText.h"
#include "AVPE/TutorialsDone.h"
#include "AVPE/Veil.h"

#include <array>
#include <functional>
#include <memory>

namespace AVPE
{
	// The game has two pictures. As it ends a frame it shows the one it drew before and draws the new one into the other. Most
	// frames begin with a wiped picture; a few, as the loading sign's, are drawn over what is there. A frame is drawn layer by
	// layer: a layer may lay a colour over those below as it begins, and one over itself too as it ends.
	class OverPicture final
	{
	public:
		using Guest = NativeWideView::Guest;

		struct Frame
		{
			PromptFrame prompts;
			MenuPanels::Frame panels;
			SharpText::Frame text;
			std::vector<TutorialsDone::Mark> marks;
			// Our bar stands in a mission's pictures, and not over the briefing before them.
			bool bar = false;
			// Over our bar and our pages, which stand in the top layer, as the mission's own figures do.
			Veil own;

			bool IsEmpty() const;
		};
		using Shown = std::shared_ptr<const Frame>;
		using Publisher = std::function<void(Shown)>;

		static inline constexpr u32 BeginLayerPc = Symbol::BeginLayer__8CRendAPIFi;
		// CRendAPI's fade over the whole picture.
		static inline constexpr u32 FadeOffset = 0x40;
		static inline constexpr u32 LayerCountOffset = 0x7C;
		// Of a layer: the colour laid before it, and the one after it.
		static inline constexpr u32 LayerPreEffectOffset = 0x20;
		static inline constexpr u32 LayerPostEffectOffset = 0x34;
		// A layer has the window of its number.
		static inline constexpr u32 LayerCount = NativePromptPlacement::WindowCount;
		static inline constexpr u32 TopLayer = 7;

		explicit OverPicture(Publisher publisher);

		// EE thread. The game begins to draw this layer.
		void BeginLayer(u32 layer, const Guest& guest);
		// What the frame that is ending has of each.
		void Take(PromptFrame prompts) { m_made.prompts = std::move(prompts); }
		void Take(MenuPanels::Frame panels) { m_made.panels = std::move(panels); }
		void Take(SharpText::Frame text) { m_made.text = std::move(text); }
		void Take(std::vector<TutorialsDone::Mark> marks) { m_made.marks = std::move(marks); }
		// The game shows its other picture now, and draws this frame.
		void EndFrame(bool bar, const Guest& guest);
		// Both pictures are gone, or a film is shown in their place.
		void Clear();

		// GS thread.
		void Show(const Frame& frame);
		void Render(const DisplayRect& display) const;

		static OverPicture& Process();

	private:
		// All drawn so far has this colour over it.
		void Lay(const Veil& veil);

		Publisher m_publisher;
		Frame m_made;
		// Over what each layer of this frame has, and over what its picture held before.
		std::array<Veil, LayerCount> m_layers{};
		Veil m_held;
		// What belongs to the picture drawn last, and to the one before, which the next frame is drawn into.
		Shown m_last;
		Shown m_before;
		bool m_blank = true;
		// GS thread.
		std::vector<TutorialsDone::Mark> m_marks;
		bool m_bar = false;
		Veil m_own;
	};
} // namespace AVPE
