// The mission's cursor, shown by the window's system in place of the game's picture. Fork-local.

#include "AVPE/GameCursor.h"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace AVPE
{
	void GameCursor::Show(const std::optional<Look>& look, const Paint& paint)
	{
		if (look == m_look)
			return;
		m_look = look;
		std::shared_ptr<const Picture> picture;
		if (look.has_value())
		{
			ImDrawList draw(ImGui::GetDrawListSharedData());
			draw._ResetForNewFrame();
			// Lines from the font's texture would need it here.
			draw.Flags = ImDrawListFlags_AntiAliasedLines | ImDrawListFlags_AntiAliasedFill;
			draw.PushClipRect({-1000.0f, -1000.0f}, {1000.0f, 1000.0f});
			paint(draw, *look);
			picture = std::make_shared<const Picture>(Rasterize(draw));
		}
		std::lock_guard lock(m_mutex);
		m_picture = std::move(picture);
	}

	std::shared_ptr<const GameCursor::Picture> GameCursor::Shown() const
	{
		std::lock_guard lock(m_mutex);
		return m_picture;
	}

	GameCursor::Picture GameCursor::Rasterize(const ImDrawList& draw)
	{
		Picture picture;
		if (draw.IdxBuffer.empty())
			return picture;
		ImVec2 least = draw.VtxBuffer[0].pos;
		ImVec2 most = least;
		for (const ImDrawVert& corner : draw.VtxBuffer)
		{
			least = {std::min(least.x, corner.pos.x), std::min(least.y, corner.pos.y)};
			most = {std::max(most.x, corner.pos.x), std::max(most.y, corner.pos.y)};
		}
		picture.hot_x = static_cast<int>(-std::floor(least.x));
		picture.hot_y = static_cast<int>(-std::floor(least.y));
		picture.width = picture.hot_x + static_cast<int>(std::ceil(most.x));
		picture.height = picture.hot_y + static_cast<int>(std::ceil(most.y));
		std::vector<std::array<float, 4>> canvas(static_cast<size_t>(picture.width) * picture.height);

		for (int first = 0; first + 2 < draw.IdxBuffer.Size; first += 3)
		{
			std::array<const ImDrawVert*, 3> corner{};
			for (int index = 0; index < 3; index++)
				corner[index] = &draw.VtxBuffer[draw.IdxBuffer[first + index]];
			const auto twice_area = [](const ImVec2 a, const ImVec2 b, const ImVec2 c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); };
			float whole = twice_area(corner[0]->pos, corner[1]->pos, corner[2]->pos);
			if (whole == 0.0f)
				continue;
			if (whole < 0.0f)
			{
				std::swap(corner[1], corner[2]);
				whole = -whole;
			}
			const auto column = [&](const float x) { return static_cast<int>(std::floor(x)) + picture.hot_x; };
			const auto row = [&](const float y) { return static_cast<int>(std::floor(y)) + picture.hot_y; };
			const auto [left, right] = std::minmax({corner[0]->pos.x, corner[1]->pos.x, corner[2]->pos.x});
			const auto [top, bottom] = std::minmax({corner[0]->pos.y, corner[1]->pos.y, corner[2]->pos.y});
			for (int y = std::max(row(top), 0); y <= std::min(row(bottom), picture.height - 1); y++)
			{
				for (int x = std::max(column(left), 0); x <= std::min(column(right), picture.width - 1); x++)
				{
					const ImVec2 at(static_cast<float>(x - picture.hot_x) + 0.5f, static_cast<float>(y - picture.hot_y) + 0.5f);
					std::array<float, 4> colour{};
					bool inside = true;
					for (int index = 0; index < 3; index++)
					{
						const ImVec2 from = corner[(index + 1) % 3]->pos;
						const ImVec2 to = corner[(index + 2) % 3]->pos;
						const float part = twice_area(from, to, at);
						// On an edge that two triangles share, it belongs to one.
						const bool owns_edge = to.y < from.y || (to.y == from.y && to.x > from.x);
						inside &= part > 0.0f || (part == 0.0f && owns_edge);
						for (int channel = 0; channel < 4; channel++)
							colour[channel] += part / whole * static_cast<float>((corner[index]->col >> (8 * channel)) & 0xFF);
					}
					if (!inside)
						continue;
					std::array<float, 4>& pixel = canvas[static_cast<size_t>(y) * picture.width + x];
					const float strength = std::clamp(colour[IM_COL32_A_SHIFT / 8] / 255.0f, 0.0f, 1.0f);
					const std::array<float, 4> laid{colour[IM_COL32_R_SHIFT / 8], colour[IM_COL32_G_SHIFT / 8], colour[IM_COL32_B_SHIFT / 8], 255.0f};
					for (int channel = 0; channel < 4; channel++)
						pixel[channel] = laid[channel] * strength + pixel[channel] * (1.0f - strength);
				}
			}
		}

		picture.pixels.reserve(canvas.size());
		for (const std::array<float, 4>& pixel : canvas)
		{
			u32 bytes = 0;
			for (int channel = 0; channel < 4; channel++)
				bytes |= static_cast<u32>(std::lround(std::clamp(pixel[channel], 0.0f, 255.0f))) << (8 * channel);
			picture.pixels.push_back(bytes);
		}
		return picture;
	}

	GameCursor& GameCursor::Process()
	{
		static GameCursor s_process_cursor;
		return s_process_cursor;
	}
} // namespace AVPE
