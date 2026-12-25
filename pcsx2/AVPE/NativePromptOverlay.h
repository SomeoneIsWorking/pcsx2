// PC-native replacement for AVP:E's PS2 button-prompt glyphs. Fork-local.

#pragma once

#include "AVPE/NativeMenuInput.h"
#include "AVPE/NativePromptGlyphs.h"
#include "AVPE/NativePromptKeys.h"
#include "AVPE/PresentedDisplay.h"
#include "AVPE/Veil.h"

#include <atomic>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct ImDrawList;

namespace AVPE
{
	// One drawn prompt glyph, the menu item it belongs to and that item's PC key, in
	// guest framebuffer pixels (top-left origin).
	struct PromptRect
	{
		PromptKey key;
		u32 item = 0;
		float left = 0.0f;
		float top = 0.0f;
		float right = 0.0f;
		float bottom = 0.0f;
		// A label stands beside the cap, which therefore grows no wider for a long key name.
		bool beside_label = false;
		// The original button, for which a controller player sees that of the controller in use.
		PromptButton button = PromptButton::Cross;
		// Of the game, and what it lays over it.
		u32 layer = 0;
		Veil veil = {};
	};

	// Every prompt glyph one guest frame drew.
	struct PromptFrame
	{
		float framebuffer_width = 0.0f;
		float framebuffer_height = 0.0f;
		std::vector<PromptRect> prompts;

		// The item whose command key is `letter`.
		std::optional<u32> ItemForLetter(char letter) const;
		// The item drawn with the key of this action: Enter for Activate, Esc for Cancel.
		std::optional<u32> ItemForAction(NativeMenuInput::Action action) const;
		// The prompt whose key cap is drawn at a point normalized to the presented image.
		std::optional<PromptRect> PromptAt(float normalized_x, float normalized_y) const;
	};

	// Draws, where the guest's prompt glyphs would be, caps naming their PC keys, or the
	// buttons of the controller in use.
	// Frames arrive on the GS thread in guest order; the confirm and back labels come
	// from NativeKeyLabels.
	class NativePromptOverlay final
	{
	public:
		// The guest's glyph disc had a dark rim outside its quad.
		static inline constexpr float CoverMargin = 2.0f;

		void Publish(PromptFrame frame);
		// Draws into the current ImGui frame; GS thread only.
		void Render(const DisplayRect& display) const;

		static DisplayRect MapToDisplay(const PromptRect& prompt, const PromptFrame& frame, const DisplayRect& display);
		// How wide the confirm key's cap was last drawn, in guest framebuffer pixels; any thread.
		float ConfirmCapWidth() const { return m_confirm_cap_width.load(std::memory_order_relaxed); }
		// The label is made smaller when it is wider than the cap has room for.
		static void DrawKeyCap(ImDrawList* draw, const DisplayRect& cap, std::string_view label, float text_size, float alpha = 1.0f);

		static NativePromptOverlay& Process();

	private:
		static std::string LabelFor(const PromptRect& prompt);

		mutable std::atomic<float> m_confirm_cap_width{0.0f};

		PromptFrame m_frame;
	};
} // namespace AVPE
