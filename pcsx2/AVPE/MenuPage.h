// What the pages this port draws on the game's own menus have in common. Fork-local.

#pragma once

#include "AVPE/MissionHudTheme.h"
#include "AVPE/NativeInputCallbacks.h"
#include "AVPE/PresentedDisplay.h"

#include <string>
#include <unordered_set>

struct ImDrawList;
struct ImFont;

namespace AVPE
{
	// A panel in the middle of the window, below the game's title and above its hints. Its measures are in units of a
	// picture 720 high.
	struct MenuPage
	{
		static inline constexpr float Top = 206.0f;
		static inline constexpr float Bottom = 602.0f;
		static inline constexpr float Margin = 20.0f;

		MenuPage(const DisplayRect& display, float width, float bottom = Bottom);

		float s = 1.0f;
		DisplayRect area;

		void DrawFrame(ImDrawList* draw, const MissionHudTheme& theme) const;
		void Text(ImDrawList* draw, ImFont* font, float x, float y, float size, ImU32 color, const std::string& text) const;
		float TextWidth(ImFont* font, float size, const std::string& text) const;
		// Lit when it is what a click or Enter acts on.
		void Button(ImDrawList* draw, ImFont* font, const DisplayRect& at, float size, bool lit, const MissionHudTheme& theme, const std::string& text) const;

		static bool Contains(const DisplayRect& area, float x, float y);
		// From a share of the picture.
		static NormalizedPoint InWindow(NormalizedPoint point, const DisplayRect& display);
		// The CRender nodes that draw this item.
		static void Hide(const NativeInputCallbacks::Access& read, u32 item, std::unordered_set<u32>* nodes);
	};
} // namespace AVPE
