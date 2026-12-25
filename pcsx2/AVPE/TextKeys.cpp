// Keys named in the game's texts, for which caps are drawn. Fork-local.

#include "AVPE/TextKeys.h"

#include "AVPE/NativeDrawnItems.h"

#include <array>
#include <utility>

namespace AVPE
{
	namespace
	{
		constexpr u32 FontGlyphOf = 0x24;
		constexpr u8 NoGlyph = 0xFF;
	} // namespace

	std::vector<TextKeys::Key> TextKeys::Place(const std::string_view words, const std::vector<NativeTbdText::KeyName>& names, const u32 first, const u32 end, const u32 font, const Guest& guest)
	{
		std::vector<Key> keys;
		std::array<u8, 256> glyphs{};
		if (names.empty() || !guest.read(font + FontGlyphOf, glyphs.data(), sizeof(glyphs)))
			return keys;
		keys.reserve(names.size());
		std::vector<std::pair<u32, float>> moves;
		u32 letter = first;
		float aside = 0.0f;
		auto name = names.begin();
		for (size_t index = 0; index < words.size(); index++)
		{
			if (name != names.end() && index == name->first)
			{
				aside += Padding;
				keys.push_back({std::string(words.substr(name->first, name->size)), letter, letter});
			}
			const char character = words[index];
			if (character == '\n')
				aside = 0.0f;
			const u8 glyph = glyphs[static_cast<u8>(character)];
			if (character != '\n' && character != ' ' && glyph != NoGlyph)
			{
				u16 drawn = 0;
				if (letter >= end || !guest.read(letter, &drawn, sizeof(drawn)) || drawn != glyph)
					return {};
				if (aside != 0.0f)
					moves.emplace_back(letter + NativeDrawnItems::LetterXOffset, aside);
				letter += NativeDrawnItems::LetterStride;
			}
			if (name != names.end() && index + 1 == name->first + name->size)
			{
				keys.back().end = letter;
				aside += Padding;
				++name;
			}
		}
		for (const auto& [address, move] : moves)
		{
			float x = 0.0f;
			if (!guest.read(address, &x, sizeof(x)))
				return {};
			x += move;
			guest.write(address, &x, sizeof(x));
		}
		return keys;
	}
} // namespace AVPE
