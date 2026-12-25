// The Controls page for a controller, on the game's own options screen. Fork-local.

#pragma once

#include "AVPE/NativeInputCallbacks.h"
#include "AVPE/PadButtons.h"
#include "AVPE/PresentedDisplay.h"

#include <array>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace AVPE
{
	// The game's page shows what each button does around a picture of a PS2 pad, for the one of three layouts that has the
	// focus. This lists the same beside the buttons of the controller in use; the three layouts stay the game's to choose from.
	class PadControlsPage final
	{
	public:
		enum class Stick : u8
		{
			Left,
			Right,
			// Pressed.
			RightDown,
		};

		// One of the three; none for the button that pauses.
		struct Control
		{
			std::optional<PadButton> button;
			std::optional<Stick> stick;

			bool operator==(const Control&) const = default;
		};

		struct Row
		{
			Control control;
			std::string action;
		};
		using Columns = std::array<std::vector<Row>, 3>;

		// From the menu's text: before each action stand its place across and down, "\a082\v125 Grouping".
		static Columns Read(std::string_view text);

		// EE thread, once a frame; menu is the one that takes the input, 0 when there is none.
		void Step(const NativeInputCallbacks::Access& read, u32 menu, bool controller);
		// EE thread. Whether this CRender node belongs to the picture and is not drawn.
		bool Replaces(u32 node) const { return m_hidden.contains(node); }

		// GS thread, into the current ImGui frame.
		void Render(const DisplayRect& display) const;

		static PadControlsPage& Process();

	private:
		std::unordered_set<u32> m_hidden;
		std::string m_text;
		mutable std::mutex m_mutex;
		// Empty while the page is not shown.
		std::optional<Columns> m_columns;
	};
} // namespace AVPE
