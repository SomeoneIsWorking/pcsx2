// Draws the game's text at the window's resolution, in the game's letters. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeWideView.h"
#include "AVPE/PadButtons.h"
#include "AVPE/PresentedDisplay.h"
#include "AVPE/TextKeys.h"
#include "AVPE/Veil.h"

#include "common/Pcsx2Types.h"

#include "imgui.h"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <tuple>
#include <vector>

class GSTexture;

namespace AVPE
{
	// The letters are taken out of the packets the guest makes of them, so where they stand, their colour and their
	// fading stay the game's. Their pictures come from the sheets the game loaded, through GlyphTrace. A text drawn by
	// something else than its fonts, as a logo, stays as it is.
	class SharpText final
	{
	public:
		using Guest = NativeWideView::Guest;

		// A letter sheet as the game loaded it, red in the lowest byte, alpha up to 128.
		struct Sheet
		{
			u64 id = 0;
			int size = 0;
			std::vector<u32> texels;
		};

		// Texels, right and bottom exclusive.
		struct Box
		{
			s16 left;
			s16 top;
			s16 right;
			s16 bottom;

			auto operator<=>(const Box&) const = default;
		};

		// In pixels of the guest's frame.
		struct Letter
		{
			std::shared_ptr<const Sheet> sheet;
			Box box;
			float left;
			float top;
			// 0 to 1.
			std::array<float, 4> colour;
			DisplayRect clip;
			// A picture of a controller's button, for which the one in use is drawn.
			std::optional<PadButton> button = {};
			// Of the game, and what it lays over it.
			u32 layer = 0;
			Veil veil = {};
		};

		// The name of a key, or of the controller's button that starts, which a cap is drawn for.
		struct KeyCap
		{
			std::string label;
			float left = 0.0f;
			float right = 0.0f;
			float middle = 0.0f;
			// Of the capitals beside it.
			float ink = 0.0f;
			float alpha = 0.0f;
			DisplayRect clip{};
			// Of the game, and what it lays over it.
			u32 layer = 0;
			Veil veil = {};
		};

		struct Frame
		{
			std::vector<Letter> letters;
			std::vector<KeyCap> caps;
			// How much narrower than the frame its flat pictures are.
			float narrowing = 1.0f;
		};
		using Publisher = std::function<void(Frame)>;

		explicit SharpText(Publisher publisher);

		// EE thread. The letters CzFont::Render laid out, as addresses, and their font.
		void BeginText(u32 first, u32 end, u32 font, const Guest& guest, std::vector<TextKeys::Key> keys = {});
		// A packet is complete: when it holds letters of that text they are taken and it draws nothing.
		void TakeLetters(u32 packet, u32 end, u32 element, u32 key, const Guest& guest);
		// After the wide view has placed the windows.
		void EndFrame(const Guest& guest, float narrowing);
		void Reset();

		// GS thread.
		void Show(Frame frame) { m_shown = std::move(frame); }
		void Render(const DisplayRect& display);
		// Before the device goes.
		void Release();

		static SharpText& Process();

	private:
		struct Taken
		{
			Letter letter;
			u32 window;
			// The cap it is a part of.
			std::optional<size_t> cap = {};
		};

		// Rows of a letter's box that have ink.
		struct Ink
		{
			int first;
			int end;
		};

		struct Glyph
		{
			size_t page = 0;
			int x = 0;
			int y = 0;
			int width = 0;
			int height = 0;
		};

		struct Page
		{
			GSTexture* texture = nullptr;
			ImTextureID id = ImTextureID_Invalid;
			// Letters are put in rows.
			int x = 0;
			int y = 0;
			int row = 0;
		};

		// The original's button pictures hang below their line; ours and the keys' caps stand in the middle of its letters.
		void CentreButtons();
		// The highest letter of the line, a capital or one as tall, which says where its middle is.
		const Letter* HighestBeside(size_t index) const;
		static Ink InkOf(const Letter& letter);
		void RenderCaps(ImDrawList* draw, const DisplayRect& display, float across, float down) const;
		// A texture of the game's renderer; null when it is no sheet of letters.
		std::shared_ptr<const Sheet> ReadSheet(u32 texture, const Guest& guest);
		const Glyph* Find(const Letter& letter, int phase);
		bool Place(int width, int height, Glyph* glyph);
		void DropGlyphs();

		Publisher m_publisher;
		u32 m_first = 0;
		u32 m_end = 0;
		// The glyphs of the buttons in the text's font, by PadButton; none in most fonts.
		std::optional<std::array<u8, PadButtons::Count>> m_buttons;
		std::vector<Taken> m_taken;
		// Of this text, and the frame's caps, of which its are the last.
		std::vector<TextKeys::Key> m_keys;
		std::vector<KeyCap> m_caps;
		// By the texture's address, for this frame, and by content.
		std::map<u32, std::shared_ptr<const Sheet>> m_frame_sheets;
		std::map<u64, std::shared_ptr<const Sheet>> m_sheets;
		// Of the sheet read last.
		std::vector<u8> m_indices;

		Frame m_shown;
		std::map<std::tuple<u64, Box, int>, Glyph> m_glyphs;
		std::vector<Page> m_pages;
		float m_scale_x = 0.0f;
		float m_scale_y = 0.0f;
	};
} // namespace AVPE
