// The port's own drawings: SVG files of the program's resources as textures for ImGui. Fork-local.

#pragma once

#include "AVPE/PanelShape.h"
#include "AVPE/PresentedDisplay.h"

#include "common/Pcsx2Types.h"

#include "imgui.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

class GSTexture;

namespace AVPE
{
	// A file's units are those of a picture 720 high. It is rasterized for each scale it is drawn at, so nothing is ever
	// enlarged. GS thread only, but for Rasterize.
	class SvgArt final
	{
	public:
		// Of a box's file: what lies outside its edge, and how far from the file's border the corners reach. A corner
		// keeps its size, the rest is stretched.
		static inline constexpr float BoxPad = 4.0f;
		static inline constexpr float BoxCorner = 16.0f;

		struct Picture
		{
			ImTextureID texture = ImTextureID_Invalid;
			int width = 0;
			int height = 0;
		};

		struct Pixels
		{
			int width = 0;
			int height = 0;
			// Red in the lowest byte, not multiplied by alpha.
			std::vector<u32> data;
		};
		static std::optional<Pixels> Rasterize(std::string_view svg, float scale);

		// A drawing the program makes itself, in window pixels.
		struct Placed
		{
			Picture picture;
			int left = 0;
			int top = 0;
		};

		// `name` is the file's path under avpe/ in the resources, without its ending. Null when it cannot be drawn.
		const Picture* Find(const std::string& name, float scale);
		// `place` is the box's own edge, in window pixels.
		void DrawBox(ImDrawList* draw, const std::string& name, const DisplayRect& place, float scale, ImU32 tint = IM_COL32_WHITE);
		// The drawing known under this name, made when it is new. Null when it cannot be drawn.
		const Placed* Make(const std::string& name, const std::function<PanelShape::Drawing()>& draw);
		// Before the device goes.
		void Release();

		static SvgArt& Process();

	private:
		struct Entry
		{
			Picture picture;
			GSTexture* texture = nullptr;
			int last_frame = 0;
		};
		static void Load(const std::string& name, std::string_view svg, float scale, Entry* entry);

		std::map<std::string, std::map<float, Entry>> m_entries;

		// Of these a window's size, a menu and what is chosen in it make new ones all the time.
		static inline constexpr size_t MaxMade = 96;
		struct Made
		{
			Entry entry;
			Placed placed;
		};
		std::map<std::string, Made> m_made;
	};
} // namespace AVPE
