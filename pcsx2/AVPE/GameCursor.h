// The mission's cursor, shown by the window's system in place of the game's picture. Fork-local.

#pragma once

#include "AVPE/MissionHudLayout.h"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

struct ImDrawList;

namespace AVPE
{
	// A cursor in the picture is as old as the picture: it trails the hand by the frame, its queue and the screen's turn.
	// The system's own is where the hand is. So this only says what that one looks like, and nothing draws a second one.
	class GameCursor final
	{
	public:
		struct Look
		{
			HudFaction faction{};
			// Of the HUD, whose size it follows.
			float scale = 1.0f;
			// It is on something that an attack would go to.
			bool attacks = false;
			// What the next click on the ground sends.
			std::optional<HudCommand> armed;

			bool operator==(const Look&) const = default;
		};

		struct Picture
		{
			int width = 0;
			int height = 0;
			// Where it points.
			int hot_x = 0;
			int hot_y = 0;
			// Red, green, blue and strength in bytes, the colours already times the strength.
			std::vector<u32> pixels;
		};

		// Draws a look around the origin.
		using Paint = std::function<void(ImDrawList& draw, const Look& look)>;

		// GS thread, for each picture shown: the look, or none where the system's plain cursor does.
		void Show(const std::optional<Look>& look, const Paint& paint);
		// Any thread; another object with each change.
		std::shared_ptr<const Picture> Shown() const;

		// What the triangles of a drawing without textures look like.
		static Picture Rasterize(const ImDrawList& draw);

		static GameCursor& Process();

	private:
		std::optional<Look> m_look;
		mutable std::mutex m_mutex;
		std::shared_ptr<const Picture> m_picture;
	};
} // namespace AVPE
