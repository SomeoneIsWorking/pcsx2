// What a check or an agent asks of the running game, by command instead of by key. Fork-local.

#pragma once

#include "AVPE/ProblemReport.h"

#include "common/Pcsx2Defs.h"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace AVPE
{
	// Each command makes the call that the player's own key or click ends in, and is refused where the game does not take that now.
	// None waits: whether it was carried out is in the state. All of it on the game's thread, where the player's keys are dealt with.
	class GameCommands final
	{
	public:
		// What the player has before them.
		enum class Screen : u8
		{
			Starting,
			Loading,
			Film,
			// What the title shows after half a minute without a key.
			Demo,
			Menu,
			// In the middle of a level's load, until the player goes on.
			Briefing,
			// The mission's own, over which nothing can be ordered.
			Intro,
			Mission,
			// The message that a mission is won or lost.
			Over,
			// Before the game: the window that asks for its disc.
			Setup,
		};
		static std::string_view NameOf(Screen screen);

		struct Item
		{
			// The CRC of the game's name for it.
			u32 name = 0;
			std::string text;
		};
		struct Unit
		{
			std::string name;
			float health = 0.0f;
			// In the world, as LookAt takes it.
			float x = 0.0f;
			float y = 0.0f;
		};

		struct State
		{
			Screen screen = Screen::Starting;
			// As the game's list has it: M1, A7, P3, and MT1 for a tutorial.
			std::string level;
			std::string profile;

			// Of the menu that takes the input.
			u32 menu = 0;
			u32 focus = 0;
			std::vector<Item> items;

			float time = 0.0f; // the mission's, still while it is paused
			bool won = false;
			bool over = false;
			float credits = 0.0f;
			float camera_x = 0.0f;
			float camera_y = 0.0f;
			std::vector<Unit> selected;
			// How many units each group has.
			std::array<size_t, 4> groups{};

			// Quick saves and loads.
			bool save_busy = false;
			u32 saved = 0;
			u32 loaded = 0;
			u32 failed = 0;

			// Seconds that ClipRecorder has.
			double recorded = 0.0;
			// Why the setup window did not take the last disc.
			std::string disc_refused;
			ProblemReport::State report;

			std::string Json() const;
		};
		static State See();

		// Why it was not done; nothing when it was, or was begun.
		using Refusal = std::optional<std::string>;

		// Loads the profile of this name, or makes it. In the menus before a mission.
		static Refusal UseProfile(std::string_view name);
		// By its short name, from the menus or out of another mission.
		static Refusal OpenLevel(std::string_view short_name);
		// Ends this screen where the player could: a film, the demo, the briefing, the intro, the message at the end.
		static Refusal GoOn(std::string_view past);

		static Refusal Pause();
		// One of the menu's items, by the game's name for it, or by its CRC as "0x4161dc55".
		static Refusal OpenItem(std::string_view name);
		static Refusal Back();

		static Refusal Save();
		static Refusal Load();

		// "army", "screen" for those in the picture, or "none".
		static Refusal Select(std::string_view which);
		// One of the bar's orders by its name in KeyBindings, such as "Attack". Where it needs a place, the next click gives it.
		static Refusal Order(std::string_view name);
		// Group 1 to 4: "recall", "assign" the selected units, or "add" them.
		static Refusal Group(u32 number, std::string_view what);
		// Before a point or a click, which would do something else in a menu.
		static Refusal OnlyInMission();
		static Refusal LookAt(float x, float y);
		// "base" or "battle", the last one.
		static Refusal LookAt(std::string_view what);

		// One of the PC settings by its title in the menu, and the number of the choice.
		static Refusal Choose(std::string_view title, u32 choice);
	};
} // namespace AVPE
