// What the pages this port draws on the game's own menus have in common. Fork-local.

#include "AVPE/MenuPage.h"

#include "AVPE/NativeDrawnItems.h"

#include "imgui.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

namespace AVPE
{
	MenuPage::MenuPage(const DisplayRect& display, const float width, const float bottom)
	{
		const float page_scale = (display.bottom - display.top) / 720.0f;
		s = std::min(page_scale, (display.right - display.left) / (width + 2.0f * Margin));
		area.left = (display.left + display.right - width * s) * 0.5f;
		area.right = area.left + width * s;
		area.top = display.top + Top * page_scale;
		area.bottom = area.top + (bottom - Top) * s;
	}

	void MenuPage::DrawFrame(ImDrawList* const draw, const MissionHudTheme& theme) const
	{
		draw->AddRectFilled({area.left, area.top}, {area.right, area.bottom}, IM_COL32(6, 14, 24, 215), 10.0f * s);
		draw->AddRect({area.left, area.top}, {area.right, area.bottom}, theme.line, 10.0f * s, 1.5f * s);
	}

	void MenuPage::Text(ImDrawList* const draw, ImFont* const font, const float x, const float y, const float size, const ImU32 color, const std::string& text) const
	{
		draw->AddText(font, size * s, {std::round(x), std::round(y)}, color, text.c_str());
	}

	float MenuPage::TextWidth(ImFont* const font, const float size, const std::string& text) const
	{
		return font->CalcTextSizeA(size * s, FLT_MAX, 0.0f, text.c_str()).x;
	}

	void MenuPage::Button(ImDrawList* const draw, ImFont* const font, const DisplayRect& at, const float size, const bool lit, const MissionHudTheme& theme, const std::string& text) const
	{
		draw->AddRectFilled({at.left, at.top}, {at.right, at.bottom}, lit ? theme.hot : theme.cell, 4.0f * s);
		draw->AddRect({at.left, at.top}, {at.right, at.bottom}, lit ? theme.lit : theme.line, 4.0f * s, 1.0f * s);
		Text(draw, font, (at.left + at.right - TextWidth(font, size, text)) * 0.5f, (at.top + at.bottom - size * s) * 0.5f, size, theme.text, text);
	}

	bool MenuPage::Contains(const DisplayRect& area, const float x, const float y)
	{
		return x >= area.left && x < area.right && y >= area.top && y < area.bottom;
	}

	NormalizedPoint MenuPage::InWindow(const NormalizedPoint point, const DisplayRect& display)
	{
		return {display.left + point.x * (display.right - display.left), display.top + point.y * (display.bottom - display.top)};
	}

	void MenuPage::Hide(const NativeInputCallbacks::Access& read, const u32 item, std::unordered_set<u32>* const nodes)
	{
		nodes->insert(item + NativeDrawnItems::PictureNodeOffset);
		nodes->insert(item + NativeDrawnItems::LabelNodeOffset);
		u32 frame = 0;
		if (read.word(item + NativeDrawnItems::FocusFramePointerOffset, &frame) && frame != 0)
			nodes->insert(frame);
	}
} // namespace AVPE
