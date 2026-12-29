// Quick save, quick load and autosaves, by the game's own functions. Fork-local.

#include "AVPE/QuickSave.h"

#include "AVPE/MissionHud.h"
#include "AVPE/MissionHudModel.h"
#include "AVPE/MissionHudTheme.h"
#include "AVPE/MissionIntro.h"
#include "AVPE/NativeSaveCalls.h"
#include "ImGui/ImGuiManager.h"

#include "imgui.h"

#include <lucent/log.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <ctime>
#include <utility>

namespace AVPE
{
	namespace
	{
		using namespace std::chrono_literals;

		constexpr auto MessageTime = 2500ms;
		// By the clock, for a ticket that never ran or a mission that never came.
		constexpr auto LongestCall = 10s;
		constexpr auto LongestBriefing = 30s;
		constexpr auto LongestEnd = 30s;
		constexpr auto PressInterval = 50ms;
		// While something keeps an autosave that is due from being made.
		constexpr auto RetryInterval = 1s;

		QuickSave s_process_quick_save;

		bool ReadByte(const QuickSave::Read& read, const u32 address, u8* const value)
		{
			u32 word = 0;
			if (!read.word(address & ~3u, &word))
				return false;
			*value = static_cast<u8>(word >> ((address & 3) * 8));
			return true;
		}

		bool IsByteClear(const QuickSave::Read& read, const u32 address)
		{
			u8 value = 1;
			return ReadByte(read, address, &value) && value == 0;
		}

		// Lists the saves up to this one. The game's own lists are made anew each time they are shown.
		std::vector<EECallShuttle::Request> ListCalls(const u32 profile, const u32 slot)
		{
			const auto count = [profile](const u32 slots) {
				return EECallShuttle::Request{.function = Symbol::memset, .arguments = {profile + SaveSlots::CountOffset, slots, 1, 0}};
			};
			constexpr u64 Forget = ~u64{0};
			return {
				{.function = Symbol::SetTarget__8CProfileFi, .arguments = {profile, 0, 0, 0}},
				{.function = Symbol::GameName__8CProfileFi, .arguments = {profile, Forget, 0, 0}},
				count(std::max(slot + 1, SaveSlots::OfTheGame)),
				{.function = Symbol::GameName__8CProfileFi, .arguments = {profile, slot, 0, 0}},
				count(SaveSlots::OfTheGame),
			};
		}

		std::tm Now()
		{
			const std::time_t now = std::time(nullptr);
			std::tm parts{};
#ifdef _WIN32
			localtime_s(&parts, &now);
#else
			localtime_r(&now, &parts);
#endif
			return parts;
		}
	} // namespace

	bool QuickSave::HasProfile(const Read& read)
	{
		u8 letter = 0;
		return ReadByte(read, Symbol::CurrentProfile, &letter) && letter != 0;
	}

	bool QuickSave::CanSave(const Read& read)
	{
		u32 hud = 0;
		return HasProfile(read) && read.word(HudInstance, &hud) && read.is_object(hud) && IsByteClear(read, hud + HudBusyOffset) &&
		       IsByteClear(read, hud + HudBusyOffset + 1) && IsByteClear(read, MissionOverAddress) && !MissionIntro::Runs(read.word);
	}

	bool QuickSave::IsListed(const Read& read, const u32 slot)
	{
		u32 defs = 0;
		u32 count = 0;
		u32 def = 0;
		u32 profile = 0;
		if (!read.word(Symbol::GameList, &defs) || !read.word(Symbol::GameList + 4, &count) || count <= slot ||
			!read.word(defs + slot * sizeof(u32), &def) || !read.is_address(def) || !read.word(ProfileInstance, &profile))
		{
			return false;
		}
		const auto same = [&read](const u32 a, const u32 b) {
			u32 left = 0;
			u32 right = 0;
			return read.word(a, &left) && read.word(b, &right) && left == right;
		};
		u8 title = 0;
		return ReadByte(read, def, &title) && title != 0 && same(def + DefProfileOffset, Symbol::CurrentProfile + DefProfileOffset) &&
		       same(def + DefRevisionOffset, profile + RevisionOffset) && same(def + DefDataSizeOffset, profile + DataSizeOffset);
	}

	std::vector<SaveSlots::Save> QuickSave::SavesOfProfile(const Read& read)
	{
		const NativeSaveFolder* const folder = NativeSaveCalls::Process().Folder();
		if (folder == nullptr || !HasProfile(read))
			return {};
		return SaveSlots::In(*folder, MissionHudModel::ReadText(read, Symbol::CurrentProfile + DefPathOffset));
	}

	bool QuickSave::PlayedTime::Step(const u32 mission, const float game_time)
	{
		const float step = game_time - std::exchange(m_last, game_time);
		// Another mission, or a save loaded.
		if (std::exchange(m_mission, mission) != mission || step < 0.0f || step > LongestStep)
			m_played = 0.0f;
		else
			m_played += step;
		return m_played >= AutosaveInterval;
	}

	bool QuickSave::LoadsFrom(const NativeMenuInput::Result& menu, const bool in_mission, const bool won)
	{
		// The message that a mission is over lies over the mission. The game notes a win only after it.
		if (menu.status == NativeMenuInput::Status::MenuUnavailable || menu.menu_vtable == NativeMenuInput::ContinueMessageVtable)
			return in_mission && !won;
		constexpr std::array Menus{Symbol::__vt__9GMainMenu, Symbol::__vt__10GPauseMenu, Symbol::__vt__15GMissionEndMenu};
		return menu.Succeeded() && std::ranges::find(Menus, menu.menu_vtable) != Menus.end();
	}

	QuickSave::AfterWin QuickSave::StepAfterWin(const NativeMenuInput::Result& menu)
	{
		if (menu.menu_vtable == NativeMenuInput::ContinueMessageVtable)
			return AfterWin::GoOn;
		return menu.Succeeded() && menu.menu_vtable == Symbol::__vt__15GMissionEndMenu ? AfterWin::Load : AfterWin::Wait;
	}

	std::vector<EECallShuttle::Request> QuickSave::SaveCalls(
		const u32 profile, const u32 slot, const std::string_view title, std::atomic<Outcome>* const outcome, const Read& read)
	{
		std::vector<EECallShuttle::Request> calls = ListCalls(profile, slot);
		// Its first argument, the mission's name, is never read.
		EECallShuttle::Request save{.function = Symbol::SaveGame__8CProfileFPCcPCcii, .arguments = {profile, 0, 0, slot}};
		save.can_execute = [read] {
			const bool can = CanSave(read);
			NativeSaveCalls::Process().WriteBeside(can);
			return can;
		};
		save.buffer.assign(title.begin(), title.end());
		save.buffer.push_back(0);
		save.buffer_argument = 2;
		calls.push_back(std::move(save));
		calls.push_back({.function = Symbol::GameName__8CProfileFi, .arguments = {profile, ~u64{0}, 0, 0}, .can_execute = [read, slot, outcome] {
							 NativeSaveCalls::Process().WriteBeside(false);
							 outcome->store(IsListed(read, slot) ? Outcome::Done : Outcome::Failed);
							 return true;
						 }});
		return calls;
	}

	std::vector<EECallShuttle::Request> QuickSave::LoadCalls(
		const u32 profile, const u32 slot, const u32 shell, std::atomic<Outcome>* const outcome, const Read& read)
	{
		std::vector<EECallShuttle::Request> calls = ListCalls(profile, slot);
		// It asks the game's main loop to load. A save that cannot be loaded would end the mission all the same.
		calls.push_back({.function = Symbol::LoadGame__6CShellFi, .arguments = {shell, slot, 0, 0}, .can_execute = [read, slot, outcome] {
							 const bool listed = IsListed(read, slot);
							 outcome->store(listed ? Outcome::Done : Outcome::Failed);
							 return listed;
						 }});
		return calls;
	}

	void QuickSave::Say(std::string message)
	{
		std::lock_guard lock(m_mutex);
		m_message = std::move(message);
		m_said = Clock::now();
	}

	bool QuickSave::Queue(const Work work)
	{
		const bool automatic = work == Work::Autosaving;
		bool accepted = false;
		m_outcome.store(Outcome::Pending);
		EECallShuttle::RunTransaction([&](EECallShuttle::Transaction& transaction) {
			const Read read = MissionHud::Guest::Live().read;
			u32 profile = 0;
			if (!CanSave(read) || !read.word(ProfileInstance, &profile) || !read.is_address(profile))
				return;
			const std::string mission = SaveSlots::MissionName(read);
			// A tutorial is not worth one.
			if (automatic && mission.empty())
				return;
			const std::vector<SaveSlots::Save> saves = SavesOfProfile(read);
			const u32 slot = automatic ? SaveSlots::ForAutosave(saves) : SaveSlots::ForQuickSave(saves);
			const std::string title = SaveSlots::TitleOf(automatic ? SaveSlots::AutosaveTitle : SaveSlots::QuickSaveTitle, mission, Now());
			m_played.Restart();
			m_autosave_due.store(false, std::memory_order_relaxed);
			accepted = transaction.QueueDeferredInOrder(SaveCalls(profile, slot, title, &m_outcome, read)).Accepted();
		});
		if (accepted)
		{
			m_work = work;
			m_since = Clock::now();
		}
		return accepted;
	}

	void QuickSave::Save()
	{
		if (m_work == Work::None && !Queue(Work::Saving))
			Say("The game cannot be saved now");
	}

	void QuickSave::ObserveFrame(const Read& read)
	{
		u32 hud = 0;
		u32 time = 0;
		if (read.word(HudInstance, &hud) && read.is_object(hud) && read.word(Symbol::tGameTime__10CGameTimer, &time))
			m_autosave_due.store(m_played.Step(hud, std::bit_cast<float>(time)), std::memory_order_relaxed);
	}

	void QuickSave::AutosaveWhenDue()
	{
		const Clock::time_point now = Clock::now();
		if (!m_autosave_due.load(std::memory_order_relaxed) || !HasAutosaves() || now - m_last_try < RetryInterval)
			return;
		m_last_try = now;
		if (NativeMenuInput::Inspect().status == NativeMenuInput::Status::MenuUnavailable)
			Queue(Work::Autosaving);
	}

	void QuickSave::Load()
	{
		if (m_work != Work::None)
			return;
		const NativeMenuInput::Result menu = NativeMenuInput::Inspect();
		bool accepted = false;
		bool after_win = false;
		m_outcome.store(Outcome::Pending);
		EECallShuttle::RunTransaction([&](EECallShuttle::Transaction& transaction) {
			const Read read = MissionHud::Guest::Live().read;
			u32 hud = 0;
			u32 profile = 0;
			u32 shell = 0;
			if (!HasProfile(read) || !read.word(HudInstance, &hud))
				return;
			const bool in_mission = read.is_object(hud);
			const bool won = !IsByteClear(read, MissionWonAddress);
			after_win = won && !LoadsFrom(menu, in_mission, won) && LoadsFrom(menu, in_mission, false);
			accepted = LoadsFrom(menu, in_mission, won) &&
			           read.word(ProfileInstance, &profile) && read.is_address(profile) && read.word(ShellInstance, &shell) && read.is_address(shell) &&
			           transaction.QueueDeferredInOrder(LoadCalls(profile, SaveSlots::ForQuickSave(SavesOfProfile(read)), shell, &m_outcome, read)).Accepted();
		});
		if (after_win)
		{
			Say("Saving the win first");
			m_work = Work::NotingWin;
			m_since = m_last_press = Clock::now();
		}
		if (!accepted)
			return;
		m_work = Work::Loading;
		m_since = Clock::now();
	}

	void QuickSave::Tick()
	{
		if (m_work == Work::None)
		{
			AutosaveWhenDue();
			return;
		}
		if (m_work == Work::Briefing)
		{
			SkipBriefing();
			return;
		}
		if (m_work == Work::NotingWin)
		{
			LoadOnceWinIsNoted();
			return;
		}
		Outcome outcome = m_outcome.load();
		if (outcome == Outcome::Pending && Clock::now() - m_since < LongestCall)
			return;
		const bool automatic = m_work == Work::Autosaving;
		const bool saving = m_work == Work::Saving || automatic;
		if (saving && outcome == Outcome::Done)
		{
			const std::optional<bool> written = NativeSaveCalls::Process().Written();
			if (!written.has_value())
				return;
			if (!*written)
				outcome = Outcome::Failed;
		}
		m_work = Work::None;
		if (outcome == Outcome::Done && !saving)
		{
			// The load shows by itself.
			m_work = Work::Briefing;
			m_since = m_last_press = Clock::now();
			return;
		}
		if (!automatic)
			(outcome == Outcome::Done ? m_finished.saved : m_finished.failed)++;
		if (outcome == Outcome::Done)
			Say(automatic ? "Autosaved" : "Quick save done");
		else
			Say(automatic ? "The autosave failed" : saving ? "The quick save failed" :
															 "This profile has no quick save");
		if (outcome != Outcome::Done && saving)
			lucent::warn("avpe-quick-save", "{} failed", automatic ? "an autosave" : "the quick save");
	}

	void QuickSave::SkipBriefing()
	{
		const Clock::time_point now = Clock::now();
		if (now - m_since >= LongestBriefing)
		{
			m_work = Work::None;
			m_finished.failed++;
			return;
		}
		if (now - m_last_press < PressInterval)
			return;
		m_last_press = now;
		if (NativeMenuInput::Inspect().menu_vtable != Symbol::__vt__17GMissionGoalsMenu)
			return;
		if (NativeMenuInput::Apply(NativeMenuInput::Action::Activate).Succeeded())
		{
			m_work = Work::None;
			m_finished.loaded++;
		}
	}

	void QuickSave::LoadOnceWinIsNoted()
	{
		const Clock::time_point now = Clock::now();
		if (now - m_since >= LongestEnd)
		{
			m_work = Work::None;
			m_finished.failed++;
			return;
		}
		if (now - m_last_press < PressInterval)
			return;
		m_last_press = now;
		switch (StepAfterWin(NativeMenuInput::Inspect()))
		{
			case AfterWin::Wait:
				break;
			case AfterWin::GoOn:
				NativeMenuInput::Apply(NativeMenuInput::Action::Activate);
				break;
			case AfterWin::Load:
				m_work = Work::None;
				Load();
				// Refused for the moment.
				if (m_work == Work::None)
					m_work = Work::NotingWin;
				break;
		}
	}

	void QuickSave::Render(const DisplayRect& display) const
	{
		std::string message;
		{
			std::lock_guard lock(m_mutex);
			if (m_message.empty() || Clock::now() - m_said >= MessageTime)
				return;
			message = m_message;
		}
		const MissionHudTheme& theme = MissionHudTheme::Of(HudFaction::Marines);
		const float s = (display.bottom - display.top) / 720.0f;
		ImFont* const font = ImGuiManager::GetStandardFont();
		const ImVec2 size = font->CalcTextSizeA(20.0f * s, FLT_MAX, 0.0f, message.c_str());
		const float left = std::round((display.left + display.right - size.x) * 0.5f);
		const float top = std::round(display.top + 20.0f * s);
		ImDrawList* const draw = ImGui::GetBackgroundDrawList();
		const ImVec2 from{left - 16.0f * s, top - 8.0f * s};
		const ImVec2 to{left + size.x + 16.0f * s, top + size.y + 8.0f * s};
		draw->AddRectFilled(from, to, IM_COL32(6, 14, 24, 215), 6.0f * s);
		draw->AddRect(from, to, theme.line, 6.0f * s, 1.0f * s);
		draw->AddText(font, 20.0f * s, {left, top}, theme.text, message.c_str());
	}

	QuickSave& QuickSave::Process()
	{
		return s_process_quick_save;
	}
} // namespace AVPE
