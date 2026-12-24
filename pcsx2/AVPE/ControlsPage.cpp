// The Controls page for the keyboard and mouse. Fork-local.

#include "AVPE/ControlsPage.h"

#include "AVPE/KeyBindings.h"
#include "AVPE/MissionHudLayout.h"
#include "AVPE/MissionHudTheme.h"
#include "AVPE/NativeDrawnItems.h"
#include "ImGui/ImGuiManager.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>

namespace AVPE
{
	namespace
	{
		// In units of a picture 720 high, below the game's title and above its hints.
		constexpr float Width = 1120.0f;
		constexpr float Top = 206.0f;
		constexpr float Bottom = 602.0f;
		constexpr float Margin = 20.0f;
		constexpr float RowHeight = 24.5f;
		constexpr float KeySize = 15.0f;
		constexpr float TextSize = 17.0f;
		constexpr float TitleSize = 19.0f;
		constexpr float KeyPadding = 7.0f;
		constexpr float KeyGap = 10.0f;
		constexpr float SectionGap = 0.3f * RowHeight;
		constexpr float FirstRow = 10.0f;
		constexpr float FooterHeight = 27.0f;
		constexpr float ResetWidth = 170.0f;
		constexpr size_t ColumnCount = 3;
		constexpr float ColumnWidth = (Width - 2.0f * Margin) / static_cast<float>(ColumnCount);

		constexpr const char* Advice = "Click a key to change it, or choose it with the arrows and Enter.";

		ControlsPage s_process_controls_page;

		struct Panel
		{
			float s = 1.0f;
			DisplayRect area;

			explicit Panel(const DisplayRect& display)
			{
				const float page_scale = (display.bottom - display.top) / 720.0f;
				s = std::min(page_scale, (display.right - display.left) / (Width + 2.0f * Margin));
				area.left = (display.left + display.right - Width * s) * 0.5f;
				area.right = area.left + Width * s;
				area.top = display.top + Top * page_scale;
				area.bottom = area.top + (Bottom - Top) * s;
			}

			float Column(const size_t column) const { return area.left + (Margin + static_cast<float>(column) * ColumnWidth) * s; }
			DisplayRect Reset() const
			{
				return {area.right - (Margin + ResetWidth) * s, area.bottom - (FooterHeight + 6.0f) * s, area.right - Margin * s, area.bottom - 6.0f * s};
			}
		};

		bool Contains(const DisplayRect& area, const float x, const float y)
		{
			return x >= area.left && x < area.right && y >= area.top && y < area.bottom;
		}

		NormalizedPoint InWindow(const NormalizedPoint point, const DisplayRect& display)
		{
			return {display.left + point.x * (display.right - display.left), display.top + point.y * (display.bottom - display.top)};
		}

		std::string ActionTitle(const GameKey action)
		{
			switch (action)
			{
				case GameKey::ScrollUp:
					return "Scroll up";
				case GameKey::ScrollDown:
					return "Scroll down";
				case GameKey::ScrollLeft:
					return "Scroll left";
				case GameKey::ScrollRight:
					return "Scroll right";
				case GameKey::LastBattle:
					return "Go to the last battle";
				case GameKey::Base:
					return "Go to your base";
				case GameKey::QuickSave:
					return "Quick save";
				case GameKey::QuickLoad:
					return "Quick load";
				default:
					break;
			}
			const HudCommand order = *KeyBindings::OrderOf(action);
			switch (order)
			{
				case HudCommand::Gather:
					return "Gather bodies or skulls";
				case HudCommand::Special:
					return "Special ability";
				case HudCommand::ShiftedSpecial:
					return "Second ability";
				case HudCommand::Reinforce:
					return "Reinforcements, upgrades";
				default:
					return MissionHudLayout::Info(order).title;
			}
		}
	} // namespace

	std::vector<std::vector<ControlsPage::Section>> ControlsPage::Columns(const KeyBindings& keys)
	{
		const auto own = [&keys](const GameKey action) { return Row{keys.LabelOf(action), ActionTitle(action), action}; };
		const auto order = [&own](const HudCommand command) { return own(KeyBindings::For(command)); };
		return {
			{{"Camera", {own(GameKey::ScrollUp), own(GameKey::ScrollDown), own(GameKey::ScrollLeft), own(GameKey::ScrollRight),
							own(GameKey::LastBattle), own(GameKey::Base)}},
				{"Game", {{"Esc", "Pause, back"}, {"Enter", "Select, skip"}, own(GameKey::QuickSave), own(GameKey::QuickLoad), {"F11", "Full screen or window"}}}},
			{{"Mouse and groups", {{"Click, drag", "Select a unit, all in a box"}, {"Double-click", "Select all of a kind"},
									  {"Shift+click", "Add or remove a unit"}, {"Wheel", "Zoom"}, {"Middle drag", "Turn; click to straighten"}, {"Minimap", "Click to go there"}, {"Ctrl+1 - 4", "Make a group"}, {"1 - 4", "Select it, twice to go there"}}},
				{"Stances", {order(HudCommand::Aggressive), order(HudCommand::Defensive), order(HudCommand::StandGround), order(HudCommand::NoAttack)}}},
			{{"Orders", {{"Right-click", "Move, attack, use"}, {"Shift+right-click", "Add to the route"}, order(HudCommand::Move),
							order(HudCommand::Attack), order(HudCommand::Patrol), order(HudCommand::Follow), order(HudCommand::Waypoints),
							order(HudCommand::Stop), order(HudCommand::Gather), order(HudCommand::Special), order(HudCommand::ShiftedSpecial),
							order(HudCommand::Reinforce)}}},
		};
	}

	std::vector<ControlsPage::Target> ControlsPage::Targets(const DisplayRect& display)
	{
		const Panel panel(display);
		std::vector<Target> targets;
		const auto columns = Columns(KeyBindings::Process());
		for (u32 column = 0; column < columns.size(); column++)
		{
			const float x = panel.Column(column);
			float y = panel.area.top + FirstRow * panel.s;
			for (const Section& section : columns[column])
			{
				y += RowHeight * panel.s;
				for (const Row& row : section.rows)
				{
					if (row.game.has_value())
						targets.push_back({row.game, column, {x - 6.0f * panel.s, y, x + (ColumnWidth - 12.0f) * panel.s, y + RowHeight * panel.s}});
					y += RowHeight * panel.s;
				}
				y += SectionGap * panel.s;
			}
		}
		targets.push_back({std::nullopt, static_cast<u32>(columns.size()) - 1, panel.Reset()});
		return targets;
	}

	void ControlsPage::Step(const NativeInputCallbacks::Access& read, const u32 menu, const bool keyboard)
	{
		m_hidden.clear();
		u32 vtable = 0;
		const bool shown = keyboard && menu != 0 && read.is_object(menu) && read.word(menu, &vtable) && vtable == MenuVtable;
		if (shown != m_shown.exchange(shown, std::memory_order_relaxed))
		{
			std::lock_guard lock(m_mutex);
			m_choice = {};
		}
		if (!shown)
			return;
		m_hidden.insert(menu + NativeDrawnItems::LabelNodeOffset);
		u32 item = 0;
		read.word(menu + MissionHudModel::FirstChildOffset, &item);
		for (u32 seen = 0; seen < MaxItems && read.is_object(item); seen++)
		{
			u32 name = 0;
			if (!read.word(item, &vtable) || !read.word(item + NameOffset, &name))
				return;
			if (vtable == Symbol::__vt__18GControllerControl || vtable == Symbol::__vt__9GMenuItem || name == AcceptName)
			{
				m_hidden.insert(item + NativeDrawnItems::PictureNodeOffset);
				m_hidden.insert(item + NativeDrawnItems::LabelNodeOffset);
				u32 frame = 0;
				if (read.word(item + NativeDrawnItems::FocusFramePointerOffset, &frame) && frame != 0)
					m_hidden.insert(frame);
			}
			if (!read.word(item + MissionHudModel::NextSiblingOffset, &item))
				return;
		}
	}

	NativeMenuInput::Action ControlsPage::ActionFor(const NativeMenuInput::Action action) const
	{
		return IsShown() && action == NativeMenuInput::Action::Activate ? NativeMenuInput::Action::Cancel : action;
	}

	void ControlsPage::Point(const NormalizedPoint point, const DisplayRect& display)
	{
		if (!IsShown())
			return;
		const NormalizedPoint at = InWindow(point, display);
		const std::vector<Target> targets = Targets(display);
		const auto under = std::ranges::find_if(targets, [&at](const Target& target) { return Contains(target.area, at.x, at.y); });
		std::lock_guard lock(m_mutex);
		if (under != targets.end() && !m_choice.waiting)
			m_choice.target = static_cast<size_t>(under - targets.begin());
	}

	bool ControlsPage::Press(const NormalizedPoint point, const DisplayRect& display)
	{
		if (!IsShown())
			return false;
		const NormalizedPoint at = InWindow(point, display);
		const std::vector<Target> targets = Targets(display);
		std::lock_guard lock(m_mutex);
		m_choice.waiting = false;
		m_choice.message.clear();
		for (size_t index = 0; index < targets.size(); index++)
		{
			if (!Contains(targets[index].area, at.x, at.y))
				continue;
			m_choice.target = index;
			Choose(targets[index]);
			return true;
		}
		return Contains(Panel(display).area, at.x, at.y);
	}

	void ControlsPage::Choose(const Target& target)
	{
		if (target.game.has_value())
		{
			m_choice.waiting = true;
			return;
		}
		m_keys.Reset();
		m_choice.message = "Every key is as it was at first.";
	}

	void ControlsPage::Move(const u32 key)
	{
		// Only which target lies where matters, so any window does.
		const std::vector<Target> targets = Targets({0.0f, 0.0f, 1280.0f, 720.0f});
		const Target& from = targets[m_choice.target];
		if (key == KeyBindings::Up || key == KeyBindings::Down)
		{
			const size_t next = key == KeyBindings::Up ? m_choice.target - 1 : m_choice.target + 1;
			if (next < targets.size() && targets[next].column == from.column)
				m_choice.target = next;
			return;
		}
		const u32 column = key == KeyBindings::Left ? from.column - 1 : from.column + 1;
		std::optional<size_t> nearest;
		for (size_t index = 0; index < targets.size(); index++)
		{
			const auto distance = [&](const size_t to) { return std::abs(targets[to].area.top - from.area.top); };
			if (targets[index].column == column && (!nearest.has_value() || distance(index) < distance(*nearest)))
				nearest = index;
		}
		m_choice.target = nearest.value_or(m_choice.target);
	}

	bool ControlsPage::Key(const u32 key, const bool repeated)
	{
		if (!IsShown())
			return false;
		std::lock_guard lock(m_mutex);
		const Target target = Targets({0.0f, 0.0f, 1280.0f, 720.0f})[m_choice.target];
		const bool arrow = key >= KeyBindings::Left && key <= KeyBindings::Down;
		if (!m_choice.waiting)
		{
			if (arrow)
			{
				m_choice.message.clear();
				Move(key);
				return true;
			}
			if (key != KeyBindings::Return && key != KeyBindings::Enter && key != KeyBindings::Space)
				return false;
			m_choice.message.clear();
			if (!repeated)
				Choose(target);
			return true;
		}
		if (repeated || (key >= KeyBindings::FirstModifier && key <= KeyBindings::LastModifier))
			return true;
		m_choice.message.clear();
		if (key == KeyBindings::Escape)
		{
			m_choice.waiting = false;
			return true;
		}
		if (!KeyBindings::CanBind(key))
		{
			m_choice.message = "That key cannot be used here. Press another, or Esc to keep the old one.";
			return true;
		}
		m_choice.waiting = false;
		if (const std::optional<GameKey> other = m_keys.Bind(*target.game, key))
			m_choice.message = "\"" + ActionTitle(*other) + "\" had that key and is now on " + m_keys.LabelOf(*other) + ".";
		return true;
	}

	void ControlsPage::Render(const DisplayRect& display) const
	{
		if (!IsShown())
			return;
		Choice choice;
		{
			std::lock_guard lock(m_mutex);
			choice = m_choice;
		}
		const Panel panel(display);
		const float s = panel.s;
		const MissionHudTheme& theme = MissionHudTheme::Of(HudFaction::Marines);
		ImDrawList* const draw = ImGui::GetBackgroundDrawList();
		ImFont* const font = ImGuiManager::GetStandardFont();
		const auto text_width = [font, s](const float size, const std::string& text) { return font->CalcTextSizeA(size * s, FLT_MAX, 0.0f, text.c_str()).x; };
		const auto text = [draw, font, s](const float x, const float y, const float size, const ImU32 color, const std::string& what) {
			draw->AddText(font, size * s, {std::round(x), std::round(y)}, color, what.c_str());
		};

		draw->AddRectFilled({panel.area.left, panel.area.top}, {panel.area.right, panel.area.bottom}, IM_COL32(6, 14, 24, 215), 10.0f * s);
		draw->AddRect({panel.area.left, panel.area.top}, {panel.area.right, panel.area.bottom}, theme.line, 10.0f * s, 1.5f * s);

		const std::vector<Target> targets = Targets(display);
		const Target& chosen = targets[choice.target];
		if (chosen.game.has_value())
			draw->AddRectFilled({chosen.area.left, chosen.area.top}, {chosen.area.right, chosen.area.bottom}, theme.hot, 4.0f * s);

		const auto columns = Columns(m_keys);
		for (size_t column = 0; column < columns.size(); column++)
		{
			const float x = panel.Column(column);
			float keys = 0.0f;
			for (const Section& section : columns[column])
			{
				for (const Row& row : section.rows)
					keys = std::max(keys, text_width(KeySize, row.key));
			}
			keys += 2.0f * KeyPadding * s;
			float y = panel.area.top + FirstRow * s;
			for (const Section& section : columns[column])
			{
				text(x, y + 1.0f * s, TitleSize, theme.lit, section.title);
				y += RowHeight * s;
				for (const Row& row : section.rows)
				{
					const bool waiting = choice.waiting && row.game.has_value() && row.game == chosen.game;
					const std::string key = waiting ? "?" : row.key;
					const float key_width = text_width(KeySize, key);
					const float cap = std::max(key_width + 2.0f * KeyPadding * s, 24.0f * s);
					// Those that can be changed look like buttons.
					if (row.game.has_value())
					{
						draw->AddRectFilled({x, y + 1.0f * s}, {x + cap, y + 22.5f * s}, theme.cell, 4.0f * s);
						draw->AddRect({x, y + 1.0f * s}, {x + cap, y + 22.5f * s}, waiting ? theme.accent : theme.line, 4.0f * s, (waiting ? 2.0f : 1.0f) * s);
					}
					text(x + (cap - key_width) * 0.5f, y + 3.0f * s, KeySize, row.game.has_value() ? theme.price : theme.dim, key);
					text(x + keys + KeyGap * s, y + 2.0f * s, TextSize, theme.text, row.action);
					y += RowHeight * s;
				}
				y += SectionGap * s;
			}
		}

		const DisplayRect reset = panel.Reset();
		const bool reset_lit = !chosen.game.has_value();
		draw->AddRectFilled({reset.left, reset.top}, {reset.right, reset.bottom}, reset_lit ? theme.hot : theme.cell, 4.0f * s);
		draw->AddRect({reset.left, reset.top}, {reset.right, reset.bottom}, reset_lit ? theme.lit : theme.line, 4.0f * s, 1.0f * s);
		const std::string reset_text = "Restore all keys";
		text((reset.left + reset.right - text_width(KeySize, reset_text)) * 0.5f, reset.top + 6.0f * s, KeySize, theme.text, reset_text);

		std::string message = choice.message;
		if (message.empty())
			message = choice.waiting ? "Press the new key for \"" + ActionTitle(*chosen.game) + "\", or Esc to keep the old one." : Advice;
		text(panel.Column(0), reset.top + 5.0f * s, KeySize, choice.waiting || !choice.message.empty() ? theme.price : theme.dim, message);
	}

	ControlsPage& ControlsPage::Process()
	{
		return s_process_controls_page;
	}
} // namespace AVPE
