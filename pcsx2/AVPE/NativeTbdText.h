// PC wording for AVP:E's PS2-specific TBD strings. Fork-local.

#pragma once

#include "AVPE/KeyBindings.h"
#include "AVPE/GuestSymbols.h"
#include "common/Pcsx2Defs.h"

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace AVPE
{
	// Rewrites published TBD strings in place as each file loads, before its objects
	// read them, and again when the player changes between keyboard and controller. The same text is published under another symbol by every menu that has
	// it, so a string is known by its words. A replacement never grows the string.
	class NativeTbdText final
	{
	public:
		// CTbdFile::SetupPublics epilogue; InitTypes and object creation follow.
		static inline constexpr u32 SetupPublicsExit = Symbol::CTbdFile_SetupPublics_exit;
		// CTbdFixupManager::pSymbolTable: {mask, buckets}; a bucket is
		// {entries, last index, capacity}; an entry is {value, crc, label}.
		static inline constexpr u32 SymbolTablePointer = Symbol::pSymbolTable__16CTbdFixupManager;

		struct Access
		{
			std::function<bool(u32, void*, u32)> read;
			std::function<bool(u32, const void*, u32)> write;

			static Access Guest();
		};

		struct Wording
		{
			std::string_view original;
			// What is in braces is a key, drawn as a cap: ConfirmToken the confirm key, ScrollToken the camera's keys,
			// a default key the one the player has in its place, and any other name a key that is always the same.
			std::string_view replacement;
			// Tells of keys and the mouse, so a controller keeps the original.
			bool keyboard_only = false;
			// One line whose place has it in the middle of something.
			bool centred = false;
		};
		// Where a key's name is in a text.
		struct KeyName
		{
			size_t first = 0;
			size_t size = 0;

			bool operator==(const KeyName&) const = default;
		};
		struct Words
		{
			std::string text;
			std::vector<KeyName> keys;
		};
		static inline constexpr std::string_view ConfirmToken = "{key}";
		static inline constexpr std::string_view ScrollToken = "{scroll}";
		static const std::span<const Wording> Wordings;

		// What the player has in hand.
		struct Controls
		{
			// Of the key or button that does what the texts with ConfirmToken say.
			std::string confirm;
			bool keyboard = true;
			std::array<u32, KeyBindings::Count> keys{};

			bool operator==(const Controls&) const = default;
			static Controls Live();
			static Controls Of(std::string confirm, bool keyboard = true, const KeyBindings& keys = KeyBindings::Process());
		};

		// Gives every published PS2 text its PC wording; returns how many changed, or
		// nothing when the symbol table is unreadable.
		std::optional<u32> Rewrite(const Controls& controls, const Access& access);
		// A file with texts was loaded.
		std::optional<u32> ObserveTexts(const Controls& controls, const Access& access);
		// Changes the wording of those texts when the player takes up other controls; true when it did.
		bool Follow(const Controls& controls, const Access& access);
		// The game draws copies of its texts. For one with the wording of other controls than the
		// player's, where the text is that has the right one.
		std::optional<u32> InPlaceOf(u32 text, const Access& access) const;

		// The words of a text that names keys; empty for any other.
		Words KeysIn(u32 text, const Access& access) const;

		// The tutorials' texts stand under each other, and new words can have more or fewer lines.
		static void AlignTutorialTexts(const Access& access);

		// How far to the right a text of `font` goes, in its pixels, to have the middle of the original.
		float CentreShift(u32 text, u32 font, const Access& access) const;

		void ObserveSetupPublicsExit();
		void ObserveFrame();
		// CzFont::Render before its first letter; $t6 is the text.
		static inline constexpr u32 DrawnTextPc = Symbol::CzFont_Render_text;

		static NativeTbdText& Process();

	private:
		// A text whose words depend on the controls.
		struct Told
		{
			const Wording* wording = nullptr;
			Words shown;
			// What it said before, which copies may still say.
			std::set<std::string, std::less<>> before;
		};

		bool RewriteText(u32 text, const Controls& controls, const Access& access);
		void ListShown();

		Controls m_controls;
		std::map<u32, Told> m_told;
		// Texts of other controls, and where the right one is.
		std::map<std::string, u32, std::less<>> m_replaced;
		// The original of each centred text that is shown.
		std::map<std::string, std::string_view, std::less<>> m_centred;
		// The names of keys in each text that is shown.
		std::map<std::string, std::vector<KeyName>, std::less<>> m_keys;
	};
} // namespace AVPE
