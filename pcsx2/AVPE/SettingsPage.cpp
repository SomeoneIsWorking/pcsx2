// The PC's settings, on the game's own options screens. Fork-local.

#include "AVPE/SettingsPage.h"

#include "AVPE/KeyBindings.h"
#include "AVPE/MenuPage.h"
#include "AVPE/MissionHud.h"
#include "AVPE/NativeMenuInput.h"
#include "AVPE/PortVersion.h"
#include "AVPE/ProblemReport.h"
#include "ImGui/ImGuiManager.h"

#include "imgui.h"

#include <lucent/log.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <string>
#include <string_view>
#include <utility>

namespace AVPE
{
	namespace
	{
		using Read = NativeInputCallbacks::Access;

		// In the units of MenuPage.
		constexpr float Width = 760.0f;
		constexpr float Bottom = MenuPage::Bottom;
		constexpr float FirstRow = 8.0f;
		constexpr float RowHeight = 24.0f;
		constexpr float TextSize = 19.0f;
		constexpr float AdviceSize = 16.0f;
		constexpr float VersionSize = 12.0f;
		constexpr float ValueWidth = 330.0f;
		constexpr float ArrowWidth = 40.0f;
		constexpr float ButtonWidth = 190.0f;
		constexpr float ButtonHeight = 32.0f;
		constexpr float Inset = 10.0f;

		SettingsPage s_process_settings_page;

		std::vector<u32> ItemsOf(const Read& read, const u32 menu)
		{
			std::vector<u32> items;
			u32 item = 0;
			read.word(menu + MissionHudModel::FirstChildOffset, &item);
			while (items.size() < SettingsPage::MaxItems && read.is_object(item))
			{
				items.push_back(item);
				if (!read.word(item + MissionHudModel::NextSiblingOffset, &item))
					break;
			}
			return items;
		}

		u32 WordAt(const Read& read, const u32 address)
		{
			u32 value = 0;
			return read.word(address, &value) ? value : 0;
		}

		u32 NameOf(const Read& read, const u32 object)
		{
			return WordAt(read, object + SettingsPage::NameOffset);
		}

		float FloatAt(const Read& read, const u32 address)
		{
			return std::bit_cast<float>(WordAt(read, address));
		}

		// The game data of a menu's child with this name.
		u32 ChildData(const Read& read, const u32 data, const u32 name)
		{
			u32 field = WordAt(read, data + SettingsPage::DataFieldsOffset);
			for (u32 seen = 0; seen < SettingsPage::MaxFields && read.is_address(field); seen++)
			{
				const u32 crc = WordAt(read, field);
				if (crc == 0)
					break;
				const u32 child = WordAt(read, field + 8);
				if (crc == SettingsPage::ChildField && read.is_address(child) && WordAt(read, child + SettingsPage::DataNameOffset) == name)
					return child;
				field += 8 + (WordAt(read, field + 4) & 0xFFFF);
			}
			return 0;
		}

		std::string ReportAdvice()
		{
			const std::string what = "Saves a folder on this computer and sends nothing.";
			return KeyBindings::Process().ActionOf(KeyBindings::Report).has_value() ? what : what + " Key: " + KeyBindings::Label(KeyBindings::Report);
		}

		EECallShuttle::Request Call(const u32 menu, const u32 function, const u32 object, const u32 argument)
		{
			// Nothing is made or shown once the player has gone on.
			return {.function = function, .arguments = {object, argument, 0, 0}, .can_execute = [menu] { return NativeMenuInput::ActiveMenuObject() == menu; }};
		}
	} // namespace

	std::vector<SettingsPage::Target> SettingsPage::Targets(const DisplayRect& display)
	{
		const MenuPage page(display, Width, Bottom);
		std::vector<Target> targets;
		for (size_t index = 0; index <= ReportRow; index++)
		{
			const float top = page.area.top + (FirstRow + static_cast<float>(index) * RowHeight) * page.s;
			targets.push_back({index < ReportRow ? std::optional(static_cast<PlayerSetting>(index)) : std::nullopt, {page.area.left + Inset * page.s, top, page.area.right - Inset * page.s, top + RowHeight * page.s}});
		}
		const float right = page.area.right - MenuPage::Margin * page.s;
		const float bottom = page.area.bottom - 15.0f * page.s;
		targets.push_back({std::nullopt, {right - ButtonWidth * page.s, bottom - ButtonHeight * page.s, right, bottom}});
		return targets;
	}

	void SettingsPage::AskForReport()
	{
		ProblemReport::Process().Ask();
	}

	void SettingsPage::Show(const bool shown)
	{
		if (shown == m_shown.exchange(shown, std::memory_order_relaxed))
			return;
		std::lock_guard lock(m_mutex);
		m_choice = 0;
	}

	void SettingsPage::Step(const Guest& guest, const u32 menu, const bool keyboard)
	{
		const Read& read = guest.read;
		const auto is_pause = [&read](const u32 object) { return read.is_object(object) && WordAt(read, object) == Symbol::__vt__10GPauseMenu; };
		m_hidden.clear();
		m_page = 0;
		m_controls = false;
		// The next options menu may stand where the last one did.
		if (menu != m_asked)
			m_asked = 0;
		const std::vector<u32> items = menu != 0 && read.is_object(menu) ? ItemsOf(read, menu) : std::vector<u32>{};
		const auto audio = std::ranges::find_if(items, [&read](const u32 item) { const u32 name = NameOf(read, item); return name == AudioName || name == FrontAudioName; });
		if (audio == items.end())
		{
			Show(false);
			return;
		}
		const u32 parent = WordAt(read, menu + ParentOffset);
		if (!read.is_object(parent) || NameOf(read, parent) != NameOf(read, menu))
		{
			Show(false);
			if (AddItem(guest, menu, items, *audio, OwnName, Label) && keyboard && is_pause(parent))
				AddItem(guest, menu, items, *audio, ControlsName, ControlsLabel);
			return;
		}
		m_page = menu;
		for (const u32 item : items)
		{
			// All but the hints to choose and go back.
			if (WordAt(read, item) == Symbol::__vt__20GNonCursorableButton)
				continue;
			MenuPage::Hide(read, item, &m_hidden);
			// The difficulty's text is one of its own.
			for (const u32 part : ItemsOf(read, item))
				MenuPage::Hide(read, part, &m_hidden);
		}
		const bool paused = is_pause(WordAt(read, parent + ParentOffset));
		m_faction.store(paused ? MissionHudModel::ReadFaction(read) : HudFaction::Marines, std::memory_order_relaxed);
		const std::vector<u32> choices = ItemsOf(read, parent);
		const auto opened_by = std::ranges::find_if(choices, [&read](const u32 item) { return NameOf(read, item) == ControlsName; });
		m_controls = opened_by != choices.end() && WordAt(read, *opened_by + MissionHudModel::ObjectHandleOffset) == WordAt(read, parent + FocusedOffset);
		if (m_controls)
		{
			Show(false);
			return;
		}
		if (!IsShown())
			m_buttons = 0;
		Show(true);
		ReadPad(read);
	}

	void SettingsPage::ReadPad(const Read& read)
	{
		constexpr u32 Right = 0x20;
		constexpr u32 Left = 0x80;
		const u32 pad = WordAt(read, WordAt(read, NativeInputCallbacks::InputDeviceSingleton) + MissionHud::PadOffset);
		const u32 before = m_buttons;
		m_buttons = pad == 0 ? 0 : WordAt(read, pad + MissionHud::PadReportOffset) >> 16;
		// 0 is no report, not every button at once.
		if (before == 0 || m_buttons == 0)
			return;
		const u32 pressed = before & ~m_buttons;
		if ((pressed & (Left | Right)) != 0)
			TurnChosen((pressed & Right) != 0);
	}

	void SettingsPage::TurnChosen(const bool forward)
	{
		std::lock_guard lock(m_mutex);
		if (m_choice < PlayerSettings::Count)
			m_settings.Turn(static_cast<PlayerSetting>(m_choice), forward);
	}

	bool SettingsPage::Key(const u32 key)
	{
		if (!IsShown() || (key != KeyBindings::Left && key != KeyBindings::Right))
			return false;
		TurnChosen(key == KeyBindings::Right);
		return true;
	}

	bool SettingsPage::AddItem(const Guest& guest, const u32 menu, const std::vector<u32>& items, const u32 audio, const u32 own_name, const std::string_view label)
	{
		const Read& read = guest.read;
		const u32 vtable = WordAt(read, audio);
		const auto is_made = [read, vtable, own_name](const u32 item) { return NameOf(read, item) == own_name || (WordAt(read, item) == vtable && NameOf(read, item) == 0); };
		const auto made = std::ranges::find_if(items, is_made);
		const bool named = made != items.end() && NameOf(read, *made) == own_name;
		if (named && (WordAt(read, *made + FlagsOffset) & ShownFlag) != 0)
			return true;
		const bool asked = m_asked == menu && m_asked_name == own_name;
		if (named && !asked)
		{
			// Back from a menu this one opened, which shows its items again itself.
			m_asked = menu;
			m_asked_name = own_name;
			m_waited = 0;
			return false;
		}
		// The game may have dropped a call, for the menu was not the active one for a moment.
		if (asked && (named || made == items.end()) && ++m_waited < Patience)
			return false;
		// The data this menu was made from hangs on the item that opened it.
		u32 data = 0;
		for (const u32 item : ItemsOf(read, WordAt(read, menu + ParentOffset)))
		{
			const u32 opens = WordAt(read, item + ActionDataOffset);
			if (read.is_address(opens) && WordAt(read, opens + DataNameOffset) == NameOf(read, menu))
				data = opens;
		}
		if (data == 0)
			return false;

		std::vector<EECallShuttle::Request> calls;
		if (made == items.end())
		{
			const u32 like = ChildData(read, data, NameOf(read, audio));
			if (like == 0)
				return false;
			EECallShuttle::Request create = Call(menu, Symbol::Create__7GObjectFUiP16EditableFillData, menu, 0);
			// The guest compares whole registers, which hold a word with its sign.
			create.arguments[1] = static_cast<u64>(static_cast<s64>(static_cast<s32>(WordAt(read, like + DataClassOffset))));
			create.arguments[2] = WordAt(read, like + DataFieldsOffset);
			// One asked for earlier may only have been late.
			create.can_execute = [read, menu, is_made] { return NativeMenuInput::ActiveMenuObject() == menu && std::ranges::none_of(ItemsOf(read, menu), is_made); };
			calls.push_back(std::move(create));
		}
		else
		{
			float lowest = FloatAt(read, audio + PosOffset + 4);
			for (const u32 item : items)
			{
				if (item != *made && WordAt(read, item + PosOffset) == WordAt(read, audio + PosOffset) && (WordAt(read, item + FlagsOffset) & ShownFlag) != 0)
					lowest = std::max(lowest, FloatAt(read, item + PosOffset + 4));
			}
			const float place = lowest + ItemHeight - FloatAt(read, menu + PosOffset + 4);
			guest.write(*made + NameOffset, own_name);
			guest.write(*made + ActionDataOffset, data);
			guest.write(*made + LocalPosOffset + 4, std::bit_cast<u32>(place));
			calls.push_back(Call(menu, WordAt(read, vtable + SetPosVirtual), *made, menu + PosOffset));
			EECallShuttle::Request text = Call(menu, WordAt(read, vtable + SetTextVirtual), *made, 0);
			text.buffer.assign(label.begin(), label.end());
			text.buffer.push_back(0);
			text.buffer_argument = 1;
			calls.push_back(std::move(text));
			calls.push_back(Call(menu, WordAt(read, vtable + DisplayVirtual), *made, 1));
		}
		m_asked = menu;
		m_asked_name = own_name;
		m_waited = 0;
		std::lock_guard lock(m_mutex);
		m_calls = std::move(calls);
		return false;
	}

	void SettingsPage::Tick()
	{
		{
			std::lock_guard lock(m_mutex);
			if (m_calls.empty())
				return;
		}
		// Taken while the guest stands still: it asks for the next calls as soon as it has done these.
		EECallShuttle::RunTransaction([this](EECallShuttle::Transaction& transaction) {
			std::vector<EECallShuttle::Request> calls = TakeWanted();
			if (transaction.QueueDeferredInOrder(calls).Accepted())
				return;
			// Tried again on the next tick.
			std::lock_guard lock(m_mutex);
			m_calls = std::move(calls);
		});
	}

	std::vector<EECallShuttle::Request> SettingsPage::TakeWanted()
	{
		std::lock_guard lock(m_mutex);
		return std::exchange(m_calls, {});
	}

	u32 SettingsPage::Input(const u32 menu, const u32 action, const bool stick, const Clock::time_point now)
	{
		if (m_page == 0 || menu != m_page)
			return action;
		if (m_controls)
			return NoAction;
		if (stick)
		{
			if (now - m_moved < RepeatDelay)
				return NoAction;
			m_moved = now;
		}
		std::lock_guard lock(m_mutex);
		const size_t last = DefaultsButton;
		switch (action)
		{
			case 0:
				m_choice = m_choice == 0 ? last : m_choice - 1;
				break;
			case 1:
				m_choice = m_choice == last ? 0 : m_choice + 1;
				break;
			case 2:
			case 3:
			case 4:
				if (m_choice < PlayerSettings::Count)
					m_settings.Turn(static_cast<PlayerSetting>(m_choice), action != 2);
				else if (action == 4)
					m_choice == ReportRow ? m_report() : m_settings.Reset();
				break;
			default:
				break;
		}
		return NoAction;
	}

	void SettingsPage::Point(const NormalizedPoint point, const DisplayRect& display)
	{
		if (!IsShown())
			return;
		const NormalizedPoint at = MenuPage::InWindow(point, display);
		const std::vector<Target> targets = Targets(display);
		const auto under = std::ranges::find_if(targets, [&at](const Target& target) { return MenuPage::Contains(target.area, at.x, at.y); });
		std::lock_guard lock(m_mutex);
		if (under != targets.end())
			m_choice = static_cast<size_t>(under - targets.begin());
	}

	bool SettingsPage::Press(const NormalizedPoint point, const DisplayRect& display)
	{
		if (!IsShown())
			return false;
		const NormalizedPoint at = MenuPage::InWindow(point, display);
		const MenuPage page(display, Width, Bottom);
		const std::vector<Target> targets = Targets(display);
		for (const Target& target : targets)
		{
			if (!MenuPage::Contains(target.area, at.x, at.y))
				continue;
			if (&target == &targets[ReportRow])
				m_report();
			else if (!target.setting.has_value())
				m_settings.Reset();
			else // Left of the middle of the value is the arrow back.
				m_settings.Turn(*target.setting, at.x < target.area.right - 0.5f * ValueWidth * page.s && at.x >= target.area.right - ValueWidth * page.s ? false : true);
			return true;
		}
		return MenuPage::Contains(page.area, at.x, at.y);
	}

	void SettingsPage::Render(const DisplayRect& display) const
	{
		if (!IsShown())
			return;
		size_t choice = 0;
		{
			std::lock_guard lock(m_mutex);
			choice = m_choice;
		}
		const MenuPage page(display, Width, Bottom);
		const float s = page.s;
		const MissionHudTheme& theme = MissionHudTheme::Of(m_faction.load(std::memory_order_relaxed));
		ImDrawList* const draw = ImGui::GetBackgroundDrawList();
		ImFont* const font = ImGuiManager::GetStandardFont();
		page.DrawFrame(draw, theme);

		const std::vector<Target> targets = Targets(display);
		for (size_t index = 0; index < targets.size(); index++)
		{
			const DisplayRect& at = targets[index].area;
			const bool chosen = index == choice;
			if (index == DefaultsButton)
			{
				page.Button(draw, font, at, AdviceSize, chosen, theme, "Restore defaults");
				continue;
			}
			if (chosen)
				draw->AddRectFilled({at.left, at.top + 1.0f * s}, {at.right, at.bottom - 1.0f * s}, theme.hot, 4.0f * s);
			if (index == ReportRow)
			{
				page.Text(draw, font, at.left + Inset * s, at.top + (RowHeight - TextSize) * 0.5f * s, TextSize, chosen ? theme.lit : theme.text, ReportLabel);
				continue;
			}
			const PlayerSetting setting = *targets[index].setting;
			const bool counts = m_settings.IsPossible(setting) && (m_settings.IsOn(PlayerSetting::Look) || !PlayerSettings::BelongsToLook(setting));
			const float y = at.top + (RowHeight - TextSize) * 0.5f * s;
			page.Text(draw, font, at.left + Inset * s, y, TextSize, chosen ? theme.lit : counts ? theme.text :
																								  theme.dim,
				std::string(PlayerSettings::Title(setting)));
			const std::string value = m_settings.Shown(setting);
			const float left = at.right - ValueWidth * s;
			page.Text(draw, font, (left + at.right - page.TextWidth(font, TextSize, value)) * 0.5f, y, TextSize, counts ? theme.price : theme.dim, value);
			const float middle = (at.top + at.bottom) * 0.5f;
			const float tall = 7.0f * s;
			const ImU32 arrow = chosen ? theme.lit : theme.dim;
			const float back = left + ArrowWidth * 0.5f * s;
			const float on = at.right - ArrowWidth * 0.5f * s;
			draw->AddTriangleFilled({back + tall * 0.6f, middle - tall}, {back + tall * 0.6f, middle + tall}, {back - tall * 0.6f, middle}, arrow);
			draw->AddTriangleFilled({on - tall * 0.6f, middle - tall}, {on + tall * 0.6f, middle}, {on - tall * 0.6f, middle + tall}, arrow);
		}
		const std::string advice(choice < PlayerSettings::Count ? m_settings.Advice(static_cast<PlayerSetting>(choice)) :
								 choice == ReportRow            ? ReportAdvice() :
																  "Gives every setting here its first value.");
		page.Text(draw, font, page.area.left + (Inset + Inset) * s, targets.back().area.top + (ButtonHeight - AdviceSize) * 0.5f * s, AdviceSize, theme.dim, advice);
		page.Text(draw, font, page.area.left + (Inset + Inset) * s, page.area.bottom - (VersionSize + 7.0f) * s, VersionSize, theme.dim,
			"Version " + std::string(PortVersion()));
	}

	SettingsPage& SettingsPage::Process()
	{
		return s_process_settings_page;
	}
} // namespace AVPE
