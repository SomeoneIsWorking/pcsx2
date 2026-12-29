// The Controls page for the keyboard and mouse, on the game's own options screen. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/KeyBindings.h"
#include "AVPE/NativeInputCallbacks.h"
#include "AVPE/NativeMenuInput.h"
#include "AVPE/PresentedDisplay.h"

#include <atomic>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

namespace AVPE
{
	// The game's page is a picture of a PS2 pad with three layouts to choose from. With a
	// controller PadControlsPage stands there; the others get a list of keys in its place, and choose others there. A pause
	// has the same list, in a menu that SettingsPage opens.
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
			// Only of a key the player can change.
			std::optional<GameKey> game = std::nullopt;
		};
		struct Section
		{
			std::string title;
			std::vector<Row> rows;
		};
		// By column, then from top to bottom.
		static std::vector<std::vector<Section>> Columns(const KeyBindings& keys);

		// What a click or Enter acts on: a key to change, or without one the button that gives all back.
		struct Target
		{
			std::optional<GameKey> game;
			u32 column = 0;
			DisplayRect area;
		};
		static std::vector<Target> Targets(const DisplayRect& display);

		explicit ControlsPage(KeyBindings& keys = KeyBindings::Process())
			: m_keys(keys)
		{
		}

		// EE thread, once a frame; menu is the one that takes the input, 0 when there is none.
		// In a mission the menu is SettingsPage's, which hides its items, and this is whose mission it is.
		void Step(const NativeInputCallbacks::Access& read, u32 menu, bool keyboard, std::optional<HudFaction> mission);
		// EE thread. Whether this CRender node belongs to the pad's page and is not drawn.
		bool Replaces(u32 node) const { return m_hidden.contains(node); }
		// Accepting would choose a pad layout nobody sees, so it only leaves the page.
		NativeMenuInput::Action ActionFor(NativeMenuInput::Action action) const;
		bool IsShown() const { return m_shown.load(std::memory_order_relaxed); }

		// Host input thread; the point is a share of the picture. False leaves the input to the menu.
		void Point(NormalizedPoint point, const DisplayRect& display);
		bool Press(NormalizedPoint point, const DisplayRect& display);
		bool Key(u32 key, bool repeated);

		// GS thread, into the current ImGui frame.
		void Render(const DisplayRect& display) const;

		static ControlsPage& Process();

	private:
		struct Choice
		{
			// Of Targets().
			size_t target = 0;
			// The next key pressed is the chosen action's.
			bool waiting = false;
			std::string message;
		};
		void Choose(const Target& target);
		void Move(u32 key);

		KeyBindings& m_keys;
		std::unordered_set<u32> m_hidden;
		std::atomic<bool> m_shown{false};
		std::atomic<HudFaction> m_faction{HudFaction::Marines};
		mutable std::mutex m_mutex;
		Choice m_choice;
	};
} // namespace AVPE
