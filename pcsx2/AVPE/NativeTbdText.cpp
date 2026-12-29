// PC wording for AVP:E's PS2-specific TBD strings. Fork-local.

#include "AVPE/NativeTbdText.h"

#include "AVPE/GuestObjects.h"
#include "AVPE/InputLayout.h"
#include "AVPE/NativeDrawnItems.h"
#include "AVPE/NativeKeyLabels.h"
#include "AVPE/PadButtons.h"
#include "AVPE/TextKeys.h"

#include "vtlb.h"

#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace AVPE
{
	namespace
	{
		constexpr u32 MaxBuckets = 4096;
		constexpr u32 MaxBucketEntries = 4096;
		// Enough of a string to tell that it is none of the originals.
		constexpr size_t PrefixSize = 8;
		// Of a text that is drawn, to know it by.
		constexpr size_t MaxLength = 255;

		// GScrollingTextManager: its texts, the first one's height, that of a line.
		constexpr u32 ScrollingTexts = 0x34;
		constexpr u32 ScrollingTop = 0x48;
		constexpr u32 ScrollingLine = 0x54;
		constexpr s32 MaxScrollingTexts = 32;

		// CzFont: how wide a space is and what is between letters, the glyph of every byte, a glyph's width.
		constexpr u32 FontSpaceWidth = 0x04;
		constexpr u32 FontGlyphOf = 0x24;
		constexpr u8 NoGlyph = 0xFF;
		constexpr u32 GlyphSize = 0x10;
		constexpr u32 GlyphWidth = 0x04;
		constexpr float GlyphUnit = 16.0f;
		// One of them: its height, the text it was made of.
		constexpr u32 ScrollingTextTop = 0x70;
		constexpr u32 ScrollingTextWords = 0x7C;

		struct Bucket
		{
			u32 entries;
			s32 last;
			u32 capacity;
		};

		struct Entry
		{
			u32 value;
			u32 crc;
			u32 label;
		};

		// 0xAC is the registered sign in the menus' font.
		constexpr std::array WordingTable = std::to_array<NativeTbdText::Wording>({
			// In this font 0xAC is the Cross button.
			{"Press  \xac  to Skip Intro",
				"Press {key} to Skip", false, true},
			{"Create Profile?",
				"Profile Name:"},
			{"Press START button",
				"Press {key}", false, true},
			{"    The controller in controller port 1\n      has been removed. Reinsert the\n    controller into controller port 1\n        and press the START button\n         to continue with the game.",
				"The controller is gone.\nConnect it again and press {key}\nto continue with the game."},
			{"Error Loading Level\nPress START button to continue",
				"Error Loading Level\nPress {key} to continue"},
			{"Error Loading Level!\nA memory card (8MB) (for PlayStation\xac"
			 "2)\nis not inserted into MEMORY CARD slot 1\nPress START button to continue",
				"Error Loading Level!\nYour saved games were not found.\nPress {key} to continue"},
			{"There is insufficient space on the\nmemory card (8MB) (for PlayStation\xac"
			 "2).\nAt least %d KB is needed to save \nthis game data. \nDo you want to start?",
				"There is no room for more saved games.\nAt least %d KB is needed to save \nthis game data. \nDo you want to start?"},
			{"Format failed. Memory card (8MB) (for PlayStation\xac"
			 "2)\nis already formatted!",
				"The save file is already set up!"},
			{"Memory card (8MB) (for PlayStation\xac"
			 "2)\nis not inserted in MEMORY CARD slot 1",
				"Your saved games were not found."},
			{"Load Failed!\nA memory card (8MB) (for PlayStation\xac"
			 "2)\n is not inserted in MEMORY CARD slot 1",
				"Load Failed!\nYour saved games were not found."},
			{"A memory card (8MB) (for PlayStation\xac"
			 "2)\n is not inserted in MEMORY CARD slot 1",
				"Your saved games were not found."},
			{"Memory card (8MB) (for PlayStation\xac"
			 "2) is unformatted. \nDo you want to format?",
				"The save file is empty.\nDo you want to set it up?"},
			{"Memory card (8MB) (for PlayStation\xac"
			 "2) is unformatted.\nDo you want to format?",
				"The save file is empty.\nDo you want to set it up?"},
			{"Formatting memory card (8MB) (for PlayStation\xac"
			 "2)\ninserted in MEMORY CARD slot 1",
				"Setting up the save file"},
			{"Memory card (8MB) (for PlayStation\xac"
			 "2) is not\ninserted into MEMORY CARD slot 1.",
				"Your saved games were not found."},
			{"Please do not remove memory card (8MB)\n (for PlayStation\xac"
			 "2).\nPlease do not power off or reset the console.",
				"Please do not close the game."},
			{"Memory card (8MB) (for PlayStation\xac"
			 "2) had been changed!\nPlease go back and retry.",
				"The save file has been changed!\nPlease go back and retry."},
			{"Memory card (8MB) (for PlayStation\xac"
			 "2)\n is not inserted into MEMORY CARD slot 1.",
				"Your saved games were not found."},
			{"Saving %s.\n\nPlease do not remove memory card (8MB)\n (for PlayStation\xac"
			 "2).\nPlease do not power off or reset the console.",
				"Saving %s.\n\nPlease do not close the game."},
			{"Loading %s.\n\nPlease do not remove memory card (8MB) (for PlayStation\xac"
			 "2).\nPlease do not power off or reset the console.",
				"Loading %s.\n\nPlease do not close the game."},
			{"Save Failed!\nMemory card (8MB) (for PlayStation\xac"
			 "2) has been changed.",
				"Save Failed!\nThe save file has been changed."},
			{"An error occured while formatting\na memory card (8MB) (for PlayStation\xac"
			 "2)\nin MEMORY CARD slot 1",
				"The save file could not be set up."},
			{"Save Failed!\nThere is insufficient space on the\nmemory card (8MB) (for PlayStation\xac"
			 "2).\nAt least %d KB is needed to save\nthis game data.",
				"Save Failed!\nThere is no room for more saved games.\nAt least %d KB is needed to save\nthis game data."},
			{"Profiles do not match.\nWould you like to overwrite the profile\non the memory card (8MB) (for PlayStation\xac"
			 "2)?",
				"Profiles do not match.\nWould you like to overwrite\nthe saved profile?"},
			{"Overwriting profile\nPlease do not turn off or reset the console.\nPlease do not remove memory card (8MB) (for PlayStation\xac"
			 "2).",
				"Overwriting profile\nPlease do not close the game."},
			{"No profile exists.\nWould you like to create a profile\non the memory card (8MB) (for PlayStation\xac"
			 "2)?",
				"No profile exists.\nWould you like to create a profile?"},
			{"Creating profile and saving game.\nPlease do not turn off or reset the console.\nPlease do not remove memory card (8MB) (for PlayStation\xac"
			 "2).",
				"Creating profile and saving game.\nPlease do not close the game."},
			{"Memory card (8MB) (for PlayStation\xac"
			 "2)\nhas been removed.",
				"The save file has been removed."},
			{"Memory card (8MB) (for PlayStation\xac"
			 "2) is not formatted.\nAt least 2075KB is needed to save this game data.\nDo you want to start?",
				"The save file is not set up.\nYour game cannot be saved.\nDo you want to start?"},
			{"Memory card (8MB) (for PlayStation\xac"
			 "2) is not inserted.\nAt least 2075KB is needed to save this game data.\nDo you want to start?",
				"The save file is missing.\nYour game cannot be saved.\nDo you want to start?"},
			{"Memory card (8MB) (for PlayStation\xac"
			 "2) is not formatted.",
				"The save file is not set up."},
			{"Creating Profile...\nPlease do not turn off or reset the console.\nPlease do not remove memory card (8MB) (for PlayStation\xac"
			 "2).",
				"Creating Profile...\nPlease do not close the game."},
			{"Deleting Profile...\nPlease do not turn off or reset the console.\nPlease do not remove memory card (8MB) (for PlayStation\xac"
			 "2).",
				"Deleting Profile...\nPlease do not close the game."},
			{"Data cannot be saved because a memory card \n(8MB) (for PlayStation\xac"
			 "2) is not inserted.\nDo you want to continue the game without saving?",
				"The game cannot be saved because your saved games were not found.\nDo you want to continue the game without saving?"},
			{"Data cannot be saved because the memory card \n(8MB) (for PlayStation\xac"
			 "2) has been changed.\nDo you want to continue the game without saving?",
				"The game cannot be saved because the save file has been changed.\nDo you want to continue the game without saving?"},
			{"Memory card (8MB) (for PlayStation\xac"
			 "2) is unformatted.\n Do you want to format memory card (8MB) (for PlayStation\xac"
			 "2)?",
				"The save file is empty.\nDo you want to set it up?"},
			// The program's own names for where it saves.
			{"Memory card (128KB) (for PlayStation\xae"
			 "1)\n\nA Memory card (8MB) (for PlayStation\xae"
			 "2)\nis not inserted into MEMORY CARD slot 1.",
				"Your saved games were not found."},
			{"Pocketstation\n\nA Memory card (8MB) (for PlayStation\xae"
			 "2)\nis not inserted into MEMORY CARD slot 1.",
				"Your saved games were not found."},
			{"Memory card (8MB) (for PlayStation\xae"
			 "2)\nUNFORMATTED in MEMORY CARD slot 1",
				"The save file is not set up."},
			{"Memory card (8MB) (for PlayStation\xae"
			 "2)\nMEMORY CARD slot 1",
				"Your saved games"},
			{"Memory card (128KB) (for PlayStation\xae"
			 "1)\n\nA Memory card (8MB) (for PlayStation\xae"
			 "2)\nis not inserted into MEMORY CARD slot 2.",
				"Your saved games were not found."},
			{"Pocketstation\n\nA Memory card (8MB) (for PlayStation\xae"
			 "2)\nis not inserted into MEMORY CARD slot 2.",
				"Your saved games were not found."},
			{"Memory card (8MB) (for PlayStation\xae"
			 "2)\nUNFORMATTED in MEMORY CARD slot 2",
				"The save file is not set up."},
			{"Memory card (8MB) (for PlayStation\xae"
			 "2)\nMEMORY CARD slot 2",
				"Your saved games"},
			// Left over from the Xbox game.
			{"Recovering and loading profile.\n\nPlease don't turn off your Xbox console.",
				"Recovering and loading profile.\n\nPlease do not close the game."},
			{"Scanning\nXbox console...",
				"Looking for\nsaved games"},
			{"Exiting to Xbox Dashboard will exit from game!\nAre you sure?",
				"This closes the game!\nAre you sure?"},
			{"Your Xbox doesn't have enough free blocks to save games.\n You need to free %d more blocks.",
				"There is no room for more saved games.\nYou need to free %d more blocks."},
			// The tutorials teach the controls. The bytes from 0xA9 are the buttons, as PadButton has them.
			{"BASIC TUTORIAL\n\nThis tutorial assumes you are using the default control scheme.",
				"BASIC TUTORIAL\n\nThis tutorial uses the mouse and the keyboard.", true},
			{"ADVANCED TUTORIAL\n\nThis tutorial assumes you are using the default control scheme.",
				"ADVANCED TUTORIAL\n\nThis tutorial uses the mouse and the keyboard.", true},
			{"MARINE TUTORIAL\n\nThis tutorial assumes you are using the default control scheme.",
				"MARINE TUTORIAL\n\nThis tutorial uses the mouse and the keyboard.", true},
			{"ALIEN TUTORIAL\n\nThis tutorial assumes you are using the default control scheme.",
				"ALIEN TUTORIAL\n\nThis tutorial uses the mouse and the keyboard.", true},
			{"PREDATOR TUTORIAL\n\nThis tutorial assumes you are using the default control scheme.",
				"PREDATOR TUTORIAL\n\nThis tutorial uses the mouse and the keyboard.", true},
			{"Use the left analog stick to move the Gameplay Camera\n\nto the highlighted area. ",
				"Use {scroll} or the screen edges\n\nto go to the highlighted area.", true},
			{"Use the right analog stick to move the minimap cursor\n\nto the highlighted location and press \xac",
				"Click the highlighted location on the minimap.", true},
			{"Move your camera so that the cursor is\n\ndirectly over the nearby Marine",
				"Point at the nearby Marine with the mouse.", true},
			{"Select the Marine by pressing \xac while \n\nthe cursor is over him.",
				"Click the Marine to select him.", true},
			{"Press and HOLD \xac to grow a selection circle.\n\nRelease \xac when all the Marines are inside the circle.",
				"Hold the left button and drag a box\n\naround all the Marines.", true},
			{"Move the selected Marines with \xaa.\n\nMove them to the highlighted area.",
				"Right-click the area highlighted\n\non the minimap to send them there.", true},
			{"Place your cursor over the Drone \n\nand Press \xaa to attack it.",
				"Right-click the Drone to attack it.", true},
			{"Place your cursor over an Alien Drone and double-tap \xac",
				"Double-click an Alien Drone to select every one.", true},
			{"Hover over the Alien Warrior, hold down\n\n\xaf and press \xac to add it.",
				"Hold {Shift} and click the Alien Warrior\n\nto add it.", true},
			{"Attack-move to the highlighted square by\n\nholding down \xaf and pressing \xaa",
				"Press {A}, then click the highlighted square\n\nto attack on the way.", true},
			{"Hold down \xae to access the commands menu.",
				"Point at an order in the lower right.", true},
			{"Press \xb1 to set the unit to 'Aggressive' Mode.",
				"Press {Z} for the 'Aggressive' stance.", true},
			{"Hold down \xae, then press \xb4 \n\nto set the unit to 'Defensive' Mode.",
				"Press {X} for the 'Defensive' stance.", true},
			{"Hold down \xae, then press \xb2 \n\nto set the unit to 'Stand Ground' Mode.",
				"Press {C} for the 'Stand Ground' stance.", true},
			{"Hold down \xae, then press \xb3 \n\nto set the unit to 'No Attack' Mode.",
				"Press {V} for the 'No Attack' stance.", true},
			{"Create 3 waypoints by holding down \xae \n\nand pressing \xaa for each one.",
				"Press {W} and click 3 waypoints,\n\nthen right-click to go.", true},
			{"Use \xab to jump to the battle event",
				"Press {Space} to see the battle.", true},
			{"Use \xa9 to jump to your 'base' unit",
				"Press {Backspace} to see your base.", true},
			{"While \xb0 is pressed, press any directional button.",
				"Press {Ctrl} and {1}, {2}, {3} or {4} to make a group.", true},
			{"Press \xac anywhere on the background\n\nto deselect, and then select your group\n\nwith the directional button.",
				"Click the ground to deselect,\n\nthen press the number of your group\n\nto select it.", true},
			{"Press \xad\n\nto activate the Dropship menu.",
				"Press {R} to open the Dropship menu.", true},
			{"Order some Infantry units and press \xa9 to confirm the order.",
				"Click Infantry units, then press {Enter} to order them.", true},
			{"Note the dropship timer in the lower center of the screen.",
				"Note the dropship timer in the lower right corner.", true},
			{"Upgrade the Infantry Marine",
				"Click the Infantry's arrow.", true},
			{"Upgrade the Predator Brawler",
				"Click the Brawler's arrow.", true},
			{"Exit the Dropship menu by pressing \xad.",
				"Press {Esc} to close the Dropship menu.", true},
			{"Select your CommTech and press \xaa on this Atmo.",
				"Select the CommTech and right-click this Atmo.", true},
			{"Hover over the Sentry Gun and press \xaa to pick it up.",
				"Right-click the Sentry Gun to pick it up.", true},
			{"Drop the Sentry Gun near the Atmo by moving\n\nthere and pressing \xad.",
				"Move near the Atmo and press {Q}\n\nto drop the Sentry Gun.", true},
			{"Hover over the Sniper and press \xaa to heal her.",
				"Right-click the Sniper to heal her.", true},
			{"Select the egg and press \xad.",
				"Click the egg, press {Q}.", true},
			{"With the egg selected, press and hold \xaf \n\nthen press \xad.",
				"With the egg selected, press {E}.", true},
			{"With the Praetorian Egg selected, press \xad.",
				"Click the Praetorian Egg, press {Q}.", true},
			{"Select the Praetorian and press \xad\n\nto transform it into a Queen.",
				"Click the Praetorian and press {Q}\n\nto make it a Queen.", true},
			{"With the Queen selected, press and hold \xaf\n\nthen press \xad to create an Egg Sack.",
				"With the Queen selected, press {E}\n\nto create an Egg Sack.", true},
			{"Select the Queen and activate the\n\nupgrade menu by pressing \xad.",
				"Select the Queen and press {R}\n\nto open the upgrade menu.", true},
			{"Exit the upgrade menu by pressing \xad.",
				"Press {Esc} to close the upgrade menu.", true},
			{"Press \xad to create Hive Nodes.\n\nCreate three nodes to continue.",
				"Press {Q} to create Hive Nodes.\n\nCreate three to continue.", true},
			{"Press and hold \xae,\n\nthen Press \xab here and near the Queen\n\nto gather these corpses and move them there.",
				"Press {G}, then click here and near the Queen\n\nto gather these corpses and move them there.", true},
			{"Press \xad\n\nto activate the Shrine menu.",
				"Press {R} to open the Shrine menu.", true},
			{"Order some Predators and press \xa9 to confirm the order.",
				"Click some Predators, then press {Enter} to order them.", true},
			{"Exit the Shrine menu by pressing \xad.",
				"Press {Esc} to close the Shrine menu.", true},
			{"Deploy the Predator Gun by pressing \xad.",
				"Press {Q} to deploy the Gun.", true},
			{"Place your cursor over the Marine\n\nand press \xaa to attack it.",
				"Right-click the Marine to attack him.", true},
			{"Place your cursor over the Marine\n\nand press \xaa to acquire his Skull.",
				"Right-click the Marine to take his Skull.", true},
			{"Press and hold \xae,\n\nthen press \xab to enter Gather mode.",
				"Press {G}, then click the skulls.", true},
			{"Press \xad to cloak this predator.",
				"Press {Q} to cloak.", true},
			{"Press and hold \xaf, then\n\npress \xad to heal the Predator.",
				"Press {E} to heal the Predator.", true},
			{"Select the Shrine and press \xad\n\nto activate the ordering menu.",
				"Select the Shrine and press {R}\n\nto open the ordering menu.", true},
		});

		// The program's own texts, which no symbol table has.
		constexpr std::array ProgramTexts{Symbol::CProfile_DescribeTarget_Ps1Card1, Symbol::CProfile_DescribeTarget_Ps1Card2,
			Symbol::CProfile_DescribeTarget_Unformatted1, Symbol::CProfile_DescribeTarget_Unformatted2, Symbol::CProfile_DescribeTarget_Slot1,
			Symbol::CProfile_DescribeTarget_Slot2, Symbol::CProfile_DescribeTarget_Pocketstation1, Symbol::CProfile_DescribeTarget_Pocketstation2};

		static_assert(std::ranges::all_of(WordingTable, [](const NativeTbdText::Wording& wording) {
			return wording.original.size() >= PrefixSize && wording.original.size() <= MaxLength && wording.replacement.size() - 2 * std::ranges::count(wording.replacement, '{') <= wording.original.size();
		}));

		// Nothing when a key is not known.
		std::optional<NativeTbdText::Words> Compose(std::string_view wording, const NativeTbdText::Controls& controls, std::string (*label)(u32))
		{
			constexpr std::array Scroll{GameKey::ScrollUp, GameKey::ScrollLeft, GameKey::ScrollDown, GameKey::ScrollRight};
			const auto key_of = [&controls](const GameKey key) { return controls.keys[static_cast<size_t>(key)]; };
			NativeTbdText::Words words;
			const auto name = [&words](const std::string_view key) {
				words.keys.push_back({words.text.size(), key.size()});
				words.text += key;
			};
			while (!wording.empty())
			{
				const size_t open = wording.find('{');
				words.text += wording.substr(0, open);
				if (open == std::string_view::npos)
					break;
				const size_t close = wording.find('}', open);
				const std::string_view token = wording.substr(open, close + 1 - open);
				wording.remove_prefix(close + 1);
				if (token == NativeTbdText::ConfirmToken)
				{
					if (controls.confirm.empty())
						return std::nullopt;
					name(controls.confirm);
				}
				else if (token == NativeTbdText::ScrollToken)
				{
					if (std::ranges::all_of(Scroll, [&key_of](const GameKey key) { return key_of(key) == KeyBindings::Default(key); }))
					{
						words.text += "the arrow keys";
						continue;
					}
					for (const GameKey key : Scroll)
					{
						if (key != Scroll.front())
							words.text += ' ';
						name(label(key_of(key)));
					}
				}
				else
				{
					const std::string_view key = token.substr(1, token.size() - 2);
					size_t action = 0;
					while (action < KeyBindings::Count && KeyBindings::Label(KeyBindings::Default(static_cast<GameKey>(action))) != key)
						action++;
					name(action < KeyBindings::Count ? label(controls.keys[action]) : std::string(key));
				}
			}
			return words;
		}

		// Nothing when no key is known for it or it has no room.
		std::optional<NativeTbdText::Words> WordsFor(const NativeTbdText::Wording& wording, const NativeTbdText::Controls& controls)
		{
			if (wording.keyboard_only && !controls.keyboard)
				return NativeTbdText::Words{std::string(wording.original), {}};
			for (std::string (*const label)(u32) : {KeyBindings::Label, KeyBindings::ShortLabel})
			{
				std::optional<NativeTbdText::Words> words = Compose(wording.replacement, controls, label);
				if (!words.has_value() || words->text.size() <= wording.original.size())
					return words;
			}
			return std::nullopt;
		}

		bool Write(const u32 text, const NativeTbdText::Wording& wording, std::string words, const NativeTbdText::Access& access)
		{
			words.resize(wording.original.size() + 1, '\0');
			return access.write(text, words.data(), static_cast<u32>(words.size()));
		}

		std::string ReadText(const u32 text, const NativeTbdText::Access& access)
		{
			std::array<char, MaxLength + 1> held{};
			if (!access.read(text, held.data(), static_cast<u32>(held.size())))
				return {};
			return {held.data(), strnlen(held.data(), held.size())};
		}

		// As CzFont::GetCharacterWidth does it.
		float WidthOf(const std::string_view words, const u32 font, const NativeTbdText::Access& access)
		{
			std::array<s32, 2> widths{};
			u32 glyphs = 0;
			if (!access.read(font + FontSpaceWidth, widths.data(), sizeof(widths)) || !access.read(font + NativeDrawnItems::FontGlyphsOffset, &glyphs, sizeof(glyphs)))
				return 0.0f;
			float width = 0.0f;
			for (const char letter : words)
			{
				u8 glyph = 0;
				s16 across = 0;
				if (letter == ' ')
					width += static_cast<float>(widths[0]);
				else if (access.read(font + FontGlyphOf + static_cast<u8>(letter), &glyph, sizeof(glyph)) && glyph != NoGlyph &&
						 access.read(glyphs + (glyph + 1u) * GlyphSize + GlyphWidth, &across, sizeof(across)))
					width += static_cast<float>(widths[1]) + static_cast<float>(across) / GlyphUnit;
			}
			return width;
		}

		bool Holds(const u32 text, const std::string_view words, const NativeTbdText::Access& access)
		{
			std::vector<char> held(words.size() + 1);
			return access.read(text, held.data(), static_cast<u32>(held.size())) && held.back() == '\0' &&
			       std::string_view(held.data(), words.size()) == words;
		}
	} // namespace

	bool NativeTbdText::RewriteText(const u32 text, const Controls& controls, const Access& access)
	{
		std::array<char, PrefixSize> prefix{};
		if (!GuestObjects::IsPlausibleAddress(text) || !access.read(text, prefix.data(), PrefixSize))
			return false;
		for (const Wording& wording : WordingTable)
		{
			if (!wording.original.starts_with(std::string_view(prefix.data(), PrefixSize)) || !Holds(text, wording.original, access))
				continue;
			const Words words = WordsFor(wording, controls).value_or(Words{std::string(wording.original), {}});
			if (wording.keyboard_only || wording.replacement.find(ConfirmToken) != std::string_view::npos)
				m_told.insert_or_assign(text, Told{&wording, words, {}});
			return words.text != wording.original && Write(text, wording, words.text, access);
		}
		return false;
	}

	constinit const std::span<const NativeTbdText::Wording> NativeTbdText::Wordings = WordingTable;

	NativeTbdText::Access NativeTbdText::Access::Guest()
	{
		return {
			.read = [](const u32 address, void* destination, const u32 size) { return vtlb_memSafeReadBytes(address, destination, size); },
			.write = [](const u32 address, const void* source, const u32 size) { return vtlb_memSafeWriteBytes(address, source, size); },
		};
	}

	NativeTbdText::Controls NativeTbdText::Controls::Of(std::string confirm, const bool keyboard, const KeyBindings& keys)
	{
		Controls controls{.confirm = std::move(confirm), .keyboard = keyboard};
		for (size_t action = 0; action < controls.keys.size(); action++)
			controls.keys[action] = keys.KeyOf(static_cast<GameKey>(action));
		return controls;
	}

	NativeTbdText::Controls NativeTbdText::Controls::Live()
	{
		if (InputLayout::Process().IsController())
			return Of(std::string(PadButtons::StartName(PadButtons::Family())), false);
		return Of(NativeKeyLabels::Process().Get(NativeMenuInput::Action::Activate));
	}

	std::optional<u32> NativeTbdText::Rewrite(const Controls& controls, const Access& access)
	{
		u32 table = 0;
		std::array<u32, 2> header{};
		if (!access.read(SymbolTablePointer, &table, sizeof(table)) || table == 0 ||
			!access.read(table, header.data(), sizeof(header)) || header[0] >= MaxBuckets)
		{
			return std::nullopt;
		}
		u32 rewritten = 0;
		for (const u32 program_text : ProgramTexts)
			rewritten += RewriteText(program_text, controls, access);
		std::vector<Entry> entries;
		for (u32 index = 0; index <= header[0]; ++index)
		{
			Bucket bucket{};
			if (!access.read(header[1] + index * static_cast<u32>(sizeof(Bucket)), &bucket, sizeof(bucket)))
				return std::nullopt;
			if (bucket.last < 0)
				continue;
			entries.resize(static_cast<size_t>(bucket.last) + 1);
			if (bucket.last >= static_cast<s32>(std::min(bucket.capacity, MaxBucketEntries)) ||
				!access.read(bucket.entries, entries.data(), static_cast<u32>(entries.size() * sizeof(Entry))))
			{
				return std::nullopt;
			}
			for (const Entry& entry : entries)
				rewritten += RewriteText(entry.value, controls, access);
		}
		return rewritten;
	}

	bool NativeTbdText::Follow(const Controls& controls, const Access& access)
	{
		if (controls == m_controls)
			return false;
		m_controls = controls;
		// A file may have gone since, and something else be where its texts were.
		std::erase_if(m_told, [&access](const auto& entry) { return !Holds(entry.first, entry.second.shown.text, access); });
		for (auto& [text, told] : m_told)
		{
			std::optional<Words> words = WordsFor(*told.wording, controls);
			if (!words.has_value() || words->text == told.shown.text || !Write(text, *told.wording, words->text, access))
				continue;
			told.before.insert(std::exchange(told.shown, *std::move(words)).text);
			told.before.erase(told.shown.text);
		}
		ListShown();
		return true;
	}

	void NativeTbdText::ListShown()
	{
		m_replaced.clear();
		m_centred.clear();
		m_keys.clear();
		for (const auto& [text, told] : m_told)
		{
			if (told.wording->centred)
				m_centred.insert_or_assign(told.shown.text, told.wording->original);
			if (!told.shown.keys.empty())
				m_keys.insert_or_assign(told.shown.text, told.shown.keys);
			for (const std::string& words : told.before)
				m_replaced.insert_or_assign(words, text);
		}
	}

	std::optional<u32> NativeTbdText::InPlaceOf(const u32 text, const Access& access) const
	{
		if (m_replaced.empty())
			return std::nullopt;
		const auto found = m_replaced.find(ReadText(text, access));
		if (found == m_replaced.end() || !Holds(found->second, m_told.at(found->second).shown.text, access))
			return std::nullopt;
		return found->second;
	}

	float NativeTbdText::CentreShift(const u32 text, const u32 font, const Access& access) const
	{
		if (m_centred.empty())
			return 0.0f;
		const std::string words = ReadText(text, access);
		const auto found = m_centred.find(words);
		if (found == m_centred.end())
			return 0.0f;
		const auto keys = m_keys.find(words);
		const float caps = keys == m_keys.end() ? 0.0f : static_cast<float>(keys->second.size()) * 2.0f * TextKeys::Padding;
		return (WidthOf(found->second, font, access) - WidthOf(words, font, access) - caps) * 0.5f;
	}

	NativeTbdText::Words NativeTbdText::KeysIn(const u32 text, const Access& access) const
	{
		if (m_keys.empty())
			return {};
		const auto found = m_keys.find(ReadText(text, access));
		return found == m_keys.end() ? Words{} : Words{found->first, found->second};
	}

	std::optional<u32> NativeTbdText::ObserveTexts(const Controls& controls, const Access& access)
	{
		Follow(controls, access);
		const std::optional<u32> rewritten = Rewrite(controls, access);
		ListShown();
		return rewritten;
	}

	void NativeTbdText::ObserveSetupPublicsExit()
	{
		const std::optional<u32> rewritten = ObserveTexts(Controls::Live(), Access::Guest());
		if (!rewritten.has_value())
			lucent::warn("avpe-text", "the game's symbol table is unreadable; its PS2 texts stay");
		else if (*rewritten != 0)
			lucent::info("avpe-text", "gave {} PS2 texts their PC wording", *rewritten);
	}

	void NativeTbdText::AlignTutorialTexts(const Access& access)
	{
		struct Texts
		{
			u32 entries;
			s32 count;
		} texts{};
		u32 manager = 0;
		float top = 0.0f;
		float line = 0.0f;
		if (!access.read(Symbol::pThe__21GScrollingTextManager, &manager, sizeof(manager)) || !GuestObjects::IsPlausibleAddress(manager) ||
			!access.read(manager + ScrollingTexts, &texts, sizeof(texts)) || !access.read(manager + ScrollingTop, &top, sizeof(top)) ||
			!access.read(manager + ScrollingLine, &line, sizeof(line)))
		{
			return;
		}
		int lines = 0;
		for (s32 index = 0; index < std::min(texts.count, MaxScrollingTexts); index++)
		{
			u32 entry = 0;
			u32 text = 0;
			if (!access.read(texts.entries + static_cast<u32>(index) * sizeof(u32), &entry, sizeof(entry)) || !GuestObjects::IsPlausibleAddress(entry) ||
				!access.read(entry + ScrollingTextWords, &text, sizeof(text)))
			{
				return;
			}
			const float place = top + line * static_cast<float>(index + lines);
			access.write(entry + ScrollingTextTop, &place, sizeof(place));
			lines += static_cast<int>(std::ranges::count(ReadText(text, access), '\n'));
		}
	}

	void NativeTbdText::ObserveFrame()
	{
		const Access guest = Access::Guest();
		if (Follow(Controls::Live(), guest))
			AlignTutorialTexts(guest);
	}

	NativeTbdText& NativeTbdText::Process()
	{
		static NativeTbdText s_process_text;
		return s_process_text;
	}
} // namespace AVPE
