// What a check or an agent asks of the running game, by command instead of by key. Fork-local.

#include "AVPE/GameCommands.h"

#include "AVPE/DrawnPlaces.h"
#include "AVPE/EECallShuttle.h"
#include "AVPE/GuestSymbols.h"
#include "AVPE/KeyBindings.h"
#include "AVPE/LoadPace.h"
#include "AVPE/MissionHud.h"
#include "AVPE/MissionHudModel.h"
#include "AVPE/MissionIntro.h"
#include "AVPE/MissionSelection.h"
#include "AVPE/NativeAttractInput.h"
#include "AVPE/NativeCameraInput.h"
#include "AVPE/NativeInputCallbacks.h"
#include "AVPE/NativeMenuInput.h"
#include "AVPE/NativeMenuItems.h"
#include "AVPE/NativeProfileName.h"
#include "AVPE/NativeUnitCommands.h"
#include "AVPE/PlayerSettings.h"
#include "AVPE/QuickSave.h"
#include "AVPE/SaveSlots.h"

#include <lucent/text.h>

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <functional>
#include <utility>

namespace AVPE
{
	namespace
	{
		using Read = NativeInputCallbacks::Access;
		using Request = EECallShuttle::Request;
		using Screen = GameCommands::Screen;
		using Refusal = GameCommands::Refusal;

		constexpr std::array<std::string_view, static_cast<size_t>(Screen::Setup) + 1> ScreenNames{
			"starting", "loading", "film", "demo", "menu", "briefing", "intro", "mission", "over", "setup"};

		// Of a menu item: the text it shows.
		constexpr u32 ItemTextOffset = 0x148;
		// Where GAvPCamera looks.
		constexpr u32 LookAtOffset = 0x10C;
		// On the mission's clock, which stands at 0 until the briefing is over.
		constexpr float LatestIntroStart = 0.25f;
		// The calls that find a profile in the list take a ticket each, and only so many wait.
		constexpr u32 MostProfiles = 4;

		bool ReadFloat(const Read& read, const u32 address, float* const value)
		{
			u32 bits = 0;
			if (!read.word(address, &bits) || !std::isfinite(std::bit_cast<float>(bits)))
				return false;
			*value = std::bit_cast<float>(bits);
			return true;
		}

		bool ReadFlag(const Read& read, const u32 address)
		{
			u32 word = 0;
			return read.word(address & ~3u, &word) && ((word >> ((address & 3) * 8)) & 0xFF) != 0;
		}

		bool IsDemo(const Read& read)
		{
			u32 device = 0;
			NativeInputCallbacks::Registry registry;
			return read.word(NativeInputCallbacks::InputDeviceSingleton, &device) && read.is_object(device) &&
			       NativeInputCallbacks::ReadRegistry(device, read, &registry) &&
			       NativeAttractInput::FindCancellation(registry.entries, registry.count, read).status == NativeAttractInput::Status::Available;
		}

		Screen ScreenOf(const Read& read, const NativeMenuInput::Result& menu)
		{
			u32 player = 0;
			if (LoadPace::Process().IsStarting())
				return Screen::Starting;
			if (read.word(Symbol::pThe__12GVideoPlayer, &player) && player != 0)
				return Screen::Film;
			if (menu.Succeeded() && menu.source == NativeMenuInput::Source::MissionGoalsLoad)
				return Screen::Briefing;
			if (LoadPace::Process().IsLoadingLevel())
				return Screen::Loading;
			if (IsDemo(read))
				return Screen::Demo;
			if (menu.Succeeded())
				return menu.menu_vtable == NativeMenuInput::ContinueMessageVtable ? Screen::Over : Screen::Menu;
			// One menu is on its way out, or not made yet.
			if (menu.status != NativeMenuInput::Status::MenuUnavailable)
				return Screen::Loading;
			if (MissionIntro::Runs(read.word))
				return Screen::Intro;
			u32 hud = 0;
			float time = 0.0f;
			// Between the briefing and the intro there is a mission already. An intro begins in its first frames.
			return read.word(Symbol::pThe__11GInGameMenu, &hud) && read.is_object(hud) && ReadFloat(read, Symbol::tGameTime__10CGameTimer, &time) &&
			               time > LatestIntroStart ?
			           Screen::Mission :
			           Screen::Loading;
		}

		Screen Now()
		{
			return ScreenOf({}, NativeMenuInput::Inspect());
		}

		Refusal NotFrom(const Screen screen)
		{
			return fmt::format("the game shows: {}", GameCommands::NameOf(screen));
		}

		std::vector<GameCommands::Item> ItemsOf(const Read& read, const u32 menu)
		{
			std::vector<NativeMenuItems::PointTarget> targets;
			const char* error = "";
			std::vector<GameCommands::Item> items;
			std::vector<u32> seen;
			if (NativeMenuItems::ReadSelectableItems(menu, &targets, &error, read) != NativeMenuItems::Status::Success)
				return items;
			for (const NativeMenuItems::PointTarget& target : targets)
			{
				if (std::ranges::find(seen, target.item) != seen.end())
					continue;
				seen.push_back(target.item);
				GameCommands::Item item;
				u32 text = 0;
				NativeMenuItems::ReadItemName(target.item, &item.name, read);
				if (read.word(target.item + ItemTextOffset, &text) && text != 0)
					item.text = MissionHudModel::ReadText(read, text);
				items.push_back(std::move(item));
			}
			return items;
		}

		// One after another, each ticket whole or not at all.
		Refusal Queue(const std::function<std::vector<std::vector<Request>>(const Read& read)>& make)
		{
			Refusal refusal;
			EECallShuttle::RunTransaction([&](EECallShuttle::Transaction& transaction) {
				const std::vector<std::vector<Request>> tickets = make({});
				if (tickets.empty())
					refusal = "the game's objects for it are not there";
				for (const std::vector<Request>& ticket : tickets)
				{
					const EECallShuttle::DeferredTicket accepted = transaction.QueueDeferredInOrder(ticket);
					if (accepted.Accepted())
						continue;
					refusal = accepted.error;
					return;
				}
			});
			return refusal;
		}

		void Hand(Request& request, const std::string_view text, const u32 argument)
		{
			request.buffer.assign(text.begin(), text.end());
			request.buffer.push_back(0);
			request.buffer_argument = argument;
		}

		// Whether the game's list, which starts with a pointer and a count, has the profile there.
		bool IsProfile(const Read& read, const u32 index, const std::string_view name)
		{
			u32 list = 0;
			u32 count = 0;
			u32 profile = 0;
			return read.word(Symbol::ProfileList, &list) && read.word(Symbol::ProfileList + 4, &count) && index < count &&
			       read.word(list + index * sizeof(u32), &profile) && read.is_address(profile) && MissionHudModel::ReadText(read, profile) == name;
		}

		std::optional<u32> NameOfItem(const std::string_view name)
		{
			if (!name.starts_with("0x"))
				return MissionHudModel::NameCrc(std::string(name).c_str());
			u32 crc = 0;
			const char* const end = name.data() + name.size();
			const auto [read_to, error] = std::from_chars(name.data() + 2, end, crc, 16);
			return error == std::errc() && read_to == end ? std::optional(crc) : std::nullopt;
		}
	} // namespace

	std::string_view GameCommands::NameOf(const Screen screen)
	{
		return ScreenNames[static_cast<size_t>(screen)];
	}

	GameCommands::State GameCommands::See()
	{
		State state{.report = ProblemReport::Process().See()};
		if (LoadPace::Process().IsStarting())
			return state;
		const Read read;
		const NativeMenuInput::Result menu = NativeMenuInput::Inspect();
		state.screen = ScreenOf(read, menu);
		state.level = SaveSlots::RunningLevel(read);
		if (QuickSave::HasProfile(read))
			state.profile = MissionHudModel::ReadText(read, Symbol::CurrentProfile);
		if (menu.Succeeded())
		{
			NativeMenuItems::ReadItemName(menu.menu, &state.menu, read);
			state.focus = menu.before.name;
			state.items = ItemsOf(read, menu.menu);
		}

		u32 hud = 0;
		if (read.word(Symbol::pThe__11GInGameMenu, &hud) && read.is_object(hud))
		{
			ReadFloat(read, Symbol::tGameTime__10CGameTimer, &state.time);
			state.won = ReadFlag(read, QuickSave::MissionWonAddress);
			state.over = ReadFlag(read, QuickSave::MissionOverAddress);
			u32 camera = 0;
			if (read.word(Symbol::pThe__10GAvPCamera, &camera) && read.is_object(camera))
			{
				ReadFloat(read, camera + LookAtOffset, &state.camera_x);
				ReadFloat(read, camera + LookAtOffset + 4, &state.camera_y);
			}
			const MissionHudModel model = MissionHudModel::Read(read);
			state.credits = model.credits;
			std::ranges::transform(model.groups, state.groups.begin(), &std::vector<u32>::size);
			for (const MissionHudUnit& unit : model.units)
			{
				Unit& seen = state.selected.emplace_back(Unit{.name = MissionHudModel::ReadUnitName(read, unit.object), .health = unit.health});
				ReadFloat(read, unit.object + DrawnPlaces::PlaceOffset, &seen.x);
				ReadFloat(read, unit.object + DrawnPlaces::PlaceOffset + 4, &seen.y);
			}
		}

		const QuickSave& saves = QuickSave::Process();
		state.save_busy = saves.IsBusy();
		state.saved = saves.Finished().saved;
		state.loaded = saves.Finished().loaded;
		state.failed = saves.Finished().failed;
		return state;
	}

	std::string GameCommands::State::Json() const
	{
		using lucent::text::json_quote;
		const auto number = [](const float value) { return fmt::format("{:.3f}", std::isfinite(value) ? value : 0.0f); };
		std::string json = fmt::format(R"({{"screen":{},"level":{},"profile":{},"menu":{{"name":"0x{:08x}","focus":"0x{:08x}","items":[)",
			json_quote(NameOf(screen)), json_quote(level), json_quote(profile), menu, focus);
		for (const Item& item : items)
			json += fmt::format(R"({}{{"name":"0x{:08x}","text":{}}})", &item == items.data() ? "" : ",", item.name, json_quote(item.text));
		json += fmt::format(R"(]}},"time":{},"won":{},"over":{},"credits":{},"camera":[{},{}],"selected":[)", number(time), won, over,
			number(credits), number(camera_x), number(camera_y));
		for (const Unit& unit : selected)
			json += fmt::format(R"({}{{"name":{},"health":{},"at":[{},{}]}})", &unit == selected.data() ? "" : ",", json_quote(unit.name),
				number(unit.health), number(unit.x), number(unit.y));
		json += fmt::format(R"(],"groups":[{},{},{},{}])", groups[0], groups[1], groups[2], groups[3]);
		json += fmt::format(R"(,"saves":{{"busy":{},"saved":{},"loaded":{},"failed":{}}},"recorded":{:.3f},"disc_refused":{},"report":{{"stage":{},"words":{},"seconds":{:.3f},"folder":{}}},"settings":{{)", save_busy, saved,
			loaded, failed, recorded, json_quote(disc_refused), json_quote(report.stage), json_quote(report.words), report.seconds, json_quote(report.folder));
		for (size_t index = 0; index < PlayerSettings::Count; index++)
		{
			const auto setting = static_cast<PlayerSetting>(index);
			json += fmt::format("{}{}:{}", index == 0 ? "" : ",", json_quote(PlayerSettings::Title(setting)), PlayerSettings::Process().ValueOf(setting));
		}
		return json + "}}";
	}

	Refusal GameCommands::UseProfile(const std::string_view name)
	{
		if (name.empty() || name.size() > NativeProfileName::MaxLength || !std::ranges::all_of(name, NativeProfileName::IsAllowed))
			return "no profile can have this name";
		const Screen screen = Now();
		u32 hud = 0;
		if ((screen != Screen::Menu && screen != Screen::Demo) || (Read{}.word(Symbol::pThe__11GInGameMenu, &hud) && screen == Screen::Menu && hud != 0))
			return NotFrom(screen);
		// As GLoadProfilePacifyMenu and GCreateProfilePacifyMenu do it. The profile's own volumes and the pad's layout are left out.
		return Queue([name = std::string(name)](const Read& read) -> std::vector<std::vector<Request>> {
			u32 profile = 0;
			u32 player = 0;
			if (!read.word(Symbol::pThe__8CProfile, &profile) || !read.is_address(profile) || !read.word(Symbol::pThe__14CPlayerProfile, &player) ||
				!read.is_address(player))
			{
				return {};
			}
			// The game saves the profile by itself after a mission only with this.
			const Request keep{.function = Symbol::memset, .arguments = {EECallShuttle::Argument(Symbol::bGame_Autosave_On__15GNewProfileMenu), 1, 1, 0}};
			std::vector<std::vector<Request>> tickets{{EECallShuttle::CallOf(Symbol::SetTarget__8CProfileFi, profile),
				EECallShuttle::CallOf(Symbol::BuildProfileList__8CProfileFv, profile)}};
			for (u32 index = 0; index < MostProfiles; index++)
			{
				Request load = EECallShuttle::CallOf(Symbol::LoadProfile__8CProfileFi, profile, index);
				load.can_execute = [read, index, name] { return IsProfile(read, index, name); };
				tickets.push_back({std::move(load), keep});
			}
			Request clear = EECallShuttle::CallOf(Symbol::Clear__14CPlayerProfileFv, player);
			clear.can_execute = [read, name] {
				u32 count = 0;
				if (!read.word(Symbol::ProfileList + 4, &count))
					return false;
				for (u32 index = 0; index < count; index++)
				{
					if (IsProfile(read, index, name))
						return false;
				}
				return true;
			};
			Request create = EECallShuttle::CallOf(Symbol::CreateProfile__8CProfileFPCc, profile);
			Hand(create, name, 1);
			tickets.push_back({std::move(clear), std::move(create), keep});
			return tickets;
		});
	}

	Refusal GameCommands::OpenLevel(const std::string_view short_name)
	{
		const Screen screen = Now();
		if (screen != Screen::Menu && screen != Screen::Demo && screen != Screen::Mission && screen != Screen::Over)
			return NotFrom(screen);
		const std::optional<SaveSlots::Level> level =
			SaveSlots::FindLevel({}, [short_name](const SaveSlots::Level& one) { return !short_name.empty() && one.short_name == short_name; });
		if (!level.has_value())
			return "the game's list has no such level";
		// The shell's main loop then loads it, as after a mission's choice in the menus.
		return Queue([&level](const Read&) -> std::vector<std::vector<Request>> {
			Request open{.function = Symbol::SetNextLevel__6CShellFPCc};
			Hand(open, level->file, 0);
			return {{std::move(open)}};
		});
	}

	Refusal GameCommands::GoOn(const std::string_view past)
	{
		const Screen screen = Now();
		constexpr std::array Ends{Screen::Film, Screen::Demo, Screen::Briefing, Screen::Intro, Screen::Over};
		if (NameOf(screen) != past || std::ranges::find(Ends, screen) == Ends.end())
			return NotFrom(screen);
		const NativeMenuInput::Result result = NativeMenuInput::Apply(NativeMenuInput::Action::Activate);
		return result.Succeeded() ? Refusal() : Refusal(result.error);
	}

	Refusal GameCommands::Pause()
	{
		if (const Screen screen = Now(); screen != Screen::Mission)
			return NotFrom(screen);
		return NativeUnitCommands::Process().Pause() ? Refusal() : "too many orders wait";
	}

	Refusal GameCommands::OpenItem(const std::string_view name)
	{
		const NativeMenuInput::Result menu = NativeMenuInput::Inspect();
		if (const Screen screen = ScreenOf({}, menu); screen != Screen::Menu)
			return NotFrom(screen);
		const std::optional<u32> wanted = NameOfItem(name);
		std::vector<NativeMenuItems::PointTarget> targets;
		const char* error = "";
		if (!wanted.has_value() || NativeMenuItems::ReadSelectableItems(menu.menu, &targets, &error) != NativeMenuItems::Status::Success)
			return "the menu cannot be read, or this is no name";
		const auto is_meant = [&wanted](const NativeMenuItems::PointTarget& target) {
			u32 crc = 0;
			return NativeMenuItems::ReadItemName(target.item, &crc) && crc == *wanted;
		};
		const auto found = std::ranges::find_if(targets, is_meant);
		if (found == targets.end())
			return "the menu has no such item to choose";
		return Queue([item = found->item, shown = menu.menu, crc = *wanted](const Read& read) -> std::vector<std::vector<Request>> {
			u32 vtable = 0;
			u32 focus = 0;
			u32 activate = 0;
			if (!read.word(item, &vtable) || !read.word(vtable + NativeMenuItems::ItemFocusVirtual, &focus) || !read.is_address(focus) ||
				!read.word(vtable + NativeMenuItems::ItemActivateVirtual, &activate) || !read.is_address(activate))
			{
				return {};
			}
			// As a click does it. The item's own HotKeyActivate takes the focus away, and a list's row then does nothing.
			Request point = EECallShuttle::CallOf(focus, item, 1);
			point.can_execute = [read, item, shown, crc] {
				u32 current = 0;
				return NativeMenuInput::ActiveMenuObject() == shown && NativeMenuItems::ReadItemName(item, &current, read) && current == crc;
			};
			return {{std::move(point), EECallShuttle::CallOf(activate, item, 1)}};
		});
	}

	Refusal GameCommands::Back()
	{
		if (const Screen screen = Now(); screen != Screen::Menu)
			return NotFrom(screen);
		const NativeMenuInput::Result result = NativeMenuInput::Apply(NativeMenuInput::Action::Cancel);
		return result.Succeeded() ? Refusal() : Refusal(result.error);
	}

	Refusal GameCommands::Save()
	{
		QuickSave& saves = QuickSave::Process();
		if (saves.IsBusy())
			return "a save or a load is under way";
		saves.Save();
		return saves.IsBusy() ? Refusal() : "the game cannot be saved now";
	}

	Refusal GameCommands::Load()
	{
		QuickSave& saves = QuickSave::Process();
		if (saves.IsBusy())
			return "a save or a load is under way";
		saves.Load();
		return saves.IsBusy() ? Refusal() : "no save can be loaded now";
	}

	Refusal GameCommands::Select(const std::string_view which)
	{
		if (const Screen screen = Now(); screen != Screen::Mission)
			return NotFrom(screen);
		if (which == "none")
		{
			MissionSelection::Select({});
			return {};
		}
		if (which == "army")
			return MissionHud::Process().SelectArmy() ? Refusal() : "the bar is not there";
		if (which == "screen")
			return MissionHud::Process().SelectOnScreen() ? Refusal() : "the bar is not there";
		return "army, screen or none";
	}

	Refusal GameCommands::OnlyInMission()
	{
		const Screen screen = Now();
		return screen == Screen::Mission ? Refusal() : NotFrom(screen);
	}

	Refusal GameCommands::Order(const std::string_view name)
	{
		if (Refusal refusal = OnlyInMission())
			return refusal;
		for (const HudCommandInfo& order : MissionHudLayout::Commands())
		{
			if (KeyBindings::NameOf(KeyBindings::For(order.command)) == name)
				return MissionHud::Process().Order(order.command) ? Refusal() : "the bar does not offer it now";
		}
		return "there is no such order";
	}

	Refusal GameCommands::Group(const u32 number, const std::string_view what)
	{
		if (Refusal refusal = OnlyInMission())
			return refusal;
		if (number < 1 || number > NativeUnitCommands::GroupHotkeys.size())
			return "number is 1 to 4";
		const u32 group = number - 1;
		if (what == "add")
			return MissionHud::Process().AddToGroup(group) ? Refusal() : "the bar is not there";
		if (what != "recall" && what != "assign")
			return "recall, assign or add";
		NativeUnitCommands& commands = NativeUnitCommands::Process();
		return (what == "recall" ? commands.RecallGroup(group) : commands.AssignGroup(group)) ? Refusal() : "too many orders wait";
	}

	Refusal GameCommands::LookAt(const float x, const float y)
	{
		if (const Screen screen = Now(); screen != Screen::Mission)
			return NotFrom(screen);
		const NativeCameraInput::Result result = NativeCameraInput::LookAt(x, y);
		return result.Succeeded() ? Refusal() : Refusal(result.error);
	}

	Refusal GameCommands::LookAt(const std::string_view what)
	{
		if (const Screen screen = Now(); screen != Screen::Mission)
			return NotFrom(screen);
		if (what != "base" && what != "battle")
			return "base, battle, or a place";
		NativeUnitCommands& commands = NativeUnitCommands::Process();
		return (what == "base" ? commands.JumpToBase() : commands.JumpToEvent()) ? Refusal() : "too many orders wait";
	}

	Refusal GameCommands::Choose(const std::string_view title, const u32 choice)
	{
		for (size_t index = 0; index < PlayerSettings::Count; index++)
		{
			const auto setting = static_cast<PlayerSetting>(index);
			if (PlayerSettings::Title(setting) != title)
				continue;
			if (choice >= PlayerSettings::Choices(setting) || !PlayerSettings::Process().IsPossible(setting))
				return "the setting does not have this choice here";
			PlayerSettings::Process().Choose(setting, choice);
			return {};
		}
		return "there is no such setting";
	}
} // namespace AVPE
