// The game's flat menu panels, drawn at the window's resolution. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeWideView.h"
#include "AVPE/PanelShape.h"
#include "AVPE/PresentedDisplay.h"
#include "AVPE/Veil.h"

#include "common/Pcsx2Types.h"

#include "imgui.h"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <vector>

namespace AVPE
{
	// A panel is a mesh of one colour in the shape of its ground, and one in the shape of its frame's line. The ground stays
	// the game's, darker and less clear, so what the game shows on it does too; the line is hidden and drawn anew, with
	// light on the ground. Shapes, places and colours are the game's own, so each faction's menu keeps its look.
	class MenuPanels final
	{
	public:
		using Guest = NativeWideView::Guest;

		enum class Kind : u8
		{
			Ground,
			Rim,
			// Around what is chosen in a list.
			Focus,
		};

		struct Outline
		{
			// Of its vertices.
			u64 id = 0;
			PanelShape shape;
		};

		struct Panel
		{
			std::shared_ptr<const Outline> outline;
			Kind kind = Kind::Ground;
			// The game draws what is chosen in a menu twice.
			bool chosen = false;
			// 0 to 1.
			std::array<float, 3> colour{};
			// From the shape's units to pixels of the guest's frame.
			PanelShape::Point scale;
			PanelShape::Point place;
			// Of the game, and what it lays over it.
			u32 layer = 0;
			Veil veil = {};
		};
		using Frame = std::vector<Panel>;
		using Publisher = std::function<void(Frame)>;

		// PS2ProcessVerts' argument, at NativeWideView::MeshPc.
		static inline constexpr u32 PoseRegister = 12;

		explicit MenuPanels(Publisher publisher);

		// EE thread. PS2ProcessVerts has its copy of the mesh's matrix, the wide view's changes in it: `stack` is its frame.
		// `pose` is the mesh's animation frame: a slider's level is one, between two of them the mesh is blended.
		// Has the mesh at MeshPc drawn as a single point.
		static void Hide(u32 stack, const Guest& guest);
		void Take(u32 submesh, float pose, u32 stack, const Guest& guest);
		// After the wide view has placed the windows.
		void EndFrame(const Guest& guest);
		void Reset();

		// GS thread.
		void Show(Frame frame) { m_shown = std::move(frame); }
		void Render(const DisplayRect& display) const;

		// A panel of the port's own pages in the same look, in window pixels. `scale` is a window's pixel for a unit of a
		// picture 720 high.
		static void DrawBox(ImDrawList* draw, const DisplayRect& place, float scale, ImU32 ground, ImU32 rim, bool chosen, bool tab);

		static MenuPanels& Process();

	private:
		struct Taken
		{
			Panel panel;
			u32 window;
		};

		// What the game had in a material this changed.
		struct Material
		{
			std::array<float, 3> colour{};
			std::array<float, 3> written{};
		};

		std::shared_ptr<const Outline> ReadOutline(u32 submesh, float pose, const Guest& guest);
		std::array<float, 3> Darken(u32 material, const Guest& guest);

		Publisher m_publisher;
		std::vector<Taken> m_taken;
		std::map<u64, std::shared_ptr<const Outline>> m_outlines;
		std::map<u32, Material> m_materials;

		Frame m_shown;
	};
} // namespace AVPE
