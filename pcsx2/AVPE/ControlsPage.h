// The Controls page for the keyboard and mouse, on the game's own options screen. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeInputCallbacks.h"
#include "AVPE/NativeMenuInput.h"
#include "AVPE/PresentedDisplay.h"

#include <atomic>
#include <string>
#include <unordered_set>
#include <vector>

namespace AVPE
{
	// The game's page is a picture of a PS2 pad with three layouts to choose from. A controller player
	// keeps it; the others get a list of keys in its place.
	class ControlsPage final
	{
	public:
		static inline constexpr u32 MenuVtable = Symbol::__vt__19GControlOptionsMenu;
		// GetCRC of the item that accepts the pad layout.
		static inline constexpr u32 AcceptName = 0xFC4E8C46;
		static inline constexpr u32 NameOffset = 0x1C;
		static inline constexpr u32 MaxItems = 32;

		struct Row
		{
			std::string key;
			std::string action;
		};
		struct Section
		{
			std::string title;
			std::vector<Row> rows;
		};
		// By column, then from top to bottom.
		static std::vector<std::vector<Section>> Columns();

		// EE thread, once a frame; menu is the one that takes the input, 0 when there is none.
		void Step(const NativeInputCallbacks::Access& read, u32 menu, bool keyboard);
		// EE thread. Whether this CRender node belongs to the pad's page and is not drawn.
		bool Replaces(u32 node) const { return m_hidden.contains(node); }
		// Accepting would choose a pad layout nobody sees, so it only leaves the page.
		NativeMenuInput::Action ActionFor(NativeMenuInput::Action action) const;
		bool IsShown() const { return m_shown.load(std::memory_order_relaxed); }
		// GS thread, into the current ImGui frame.
		void Render(const DisplayRect& display) const;

		static ControlsPage& Process();

	private:
		std::unordered_set<u32> m_hidden;
		std::atomic<bool> m_shown{false};
	};
} // namespace AVPE
