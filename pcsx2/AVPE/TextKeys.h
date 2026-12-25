// Keys named in the game's texts, for which caps are drawn. Fork-local.

#pragma once

#include "AVPE/NativeTbdText.h"
#include "AVPE/NativeWideView.h"

#include <string>
#include <string_view>
#include <vector>

namespace AVPE
{
	class TextKeys final
	{
	public:
		using Guest = NativeWideView::Guest;

		// The letters of one key's name, as CzFont::Render has them.
		struct Key
		{
			std::string label;
			u32 first = 0;
			u32 end = 0;
		};

		// What a cap is wider than the name on each side, in the game's pixels.
		static inline constexpr float Padding = 3.0f;

		// Finds the names among the letters laid out in [first, end) and moves the rest of their lines aside
		// for the caps. Nothing when the letters are not those words'.
		static std::vector<Key> Place(std::string_view words, const std::vector<NativeTbdText::KeyName>& names, u32 first, u32 end, u32 font, const Guest& guest);
	};
} // namespace AVPE
