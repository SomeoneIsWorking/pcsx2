// The Controls page for the keyboard and mouse. Fork-local.

#include "AVPE/ControlsPage.h"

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
		ControlsPage s_process_controls_page;

		ControlsPage::Row Order(const HudCommand command, const char* const action = nullptr)
		{
			const HudCommandInfo& info = MissionHudLayout::Info(command);
			return {std::string(1, info.key), action != nullptr ? action : info.title};
		}
	} // namespace

	std::vector<std::vector<ControlsPage::Section>> ControlsPage::Columns()
	{
		return {
			{{"Camera", {{"Arrows", "Scroll, as the screen's edges do"}, {"Wheel", "Zoom"}, {"Minimap", "Click to go there"},
							{"Space", "Go to the last battle"}, {"Backspace", "Go to your base"}}},
				{"Game", {{"Esc", "Pause, back"}, {"Enter", "Select, skip"}, {"F11", "Full screen or window"}}}},
			{{"Selection", {{"Click", "Select a unit"}, {"Drag", "Select all in a box"}, {"Double-click", "Select all of a kind"},
							   {"Shift+click", "Add or remove a unit"}, {"Ctrl+1 - 4", "Make a group"}, {"1 - 4", "Select a group, twice to go there"}}},
				{"Stances", {Order(HudCommand::Aggressive), Order(HudCommand::Defensive), Order(HudCommand::StandGround), Order(HudCommand::NoAttack)}}},
			{{"Orders", {{"Right-click", "Move, attack, use"}, {"Shift+right-click", "Add to the route"}, Order(HudCommand::Move),
							Order(HudCommand::Attack), Order(HudCommand::Patrol), Order(HudCommand::Follow), Order(HudCommand::Waypoints),
							Order(HudCommand::Stop), Order(HudCommand::Gather, "Gather bodies or skulls"), Order(HudCommand::Special, "Special ability"),
							Order(HudCommand::ShiftedSpecial, "Second ability"), Order(HudCommand::Reinforce, "Reinforcements, upgrades")}}},
		};
	}

	void ControlsPage::Step(const NativeInputCallbacks::Access& read, const u32 menu, const bool keyboard)
	{
		m_hidden.clear();
		u32 vtable = 0;
		const bool shown = keyboard && menu != 0 && read.is_object(menu) && read.word(menu, &vtable) && vtable == MenuVtable;
		m_shown.store(shown, std::memory_order_relaxed);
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

	void ControlsPage::Render(const DisplayRect& display) const
	{
		if (!IsShown())
			return;
		// In units of a picture 720 high, below the game's title and above its hints.
		constexpr float Width = 1120.0f;
		constexpr float Top = 206.0f;
		constexpr float Bottom = 596.0f;
		constexpr float Margin = 20.0f;
		constexpr float RowHeight = 28.0f;
		constexpr float KeySize = 15.0f;
		constexpr float TextSize = 17.0f;
		constexpr float TitleSize = 20.0f;
		constexpr float KeyPadding = 7.0f;
		constexpr float KeyGap = 10.0f;
		const float height = display.bottom - display.top;
		const float middle = (display.left + display.right) * 0.5f;
		const float page_scale = height / 720.0f;
		const float s = std::min(page_scale, (display.right - display.left) / (Width + 2.0f * Margin));
		const float top = display.top + Top * page_scale;
		const MissionHudTheme& theme = MissionHudTheme::Of(HudFaction::Marines);
		ImDrawList* const draw = ImGui::GetBackgroundDrawList();
		ImFont* const font = ImGuiManager::GetStandardFont();

		const float left = middle - Width * 0.5f * s;
		draw->AddRectFilled({left, top}, {left + Width * s, top + (Bottom - Top) * s}, IM_COL32(6, 14, 24, 215), 10.0f * s);
		draw->AddRect({left, top}, {left + Width * s, top + (Bottom - Top) * s}, theme.line, 10.0f * s, 1.5f * s);

		const auto columns = Columns();
		const float column_width = (Width - 2.0f * Margin) / static_cast<float>(columns.size());
		for (size_t column = 0; column < columns.size(); column++)
		{
			const float x = left + (Margin + static_cast<float>(column) * column_width) * s;
			float keys = 0.0f;
			for (const Section& section : columns[column])
			{
				for (const Row& row : section.rows)
					keys = std::max(keys, font->CalcTextSizeA(KeySize * s, FLT_MAX, 0.0f, row.key.c_str()).x);
			}
			keys += 2.0f * KeyPadding * s;
			float y = top + Margin * 0.6f * s;
			for (const Section& section : columns[column])
			{
				draw->AddText(font, TitleSize * s, {std::round(x), std::round(y)}, theme.lit, section.title.c_str());
				y += RowHeight * s;
				for (const Row& row : section.rows)
				{
					const float key_width = font->CalcTextSizeA(KeySize * s, FLT_MAX, 0.0f, row.key.c_str()).x;
					const float cap = std::max(key_width + 2.0f * KeyPadding * s, 24.0f * s);
					draw->AddRectFilled({x, y + 1.0f * s}, {x + cap, y + 24.0f * s}, theme.cell, 4.0f * s);
					draw->AddRect({x, y + 1.0f * s}, {x + cap, y + 24.0f * s}, theme.line, 4.0f * s, 1.0f * s);
					draw->AddText(font, KeySize * s, {std::round(x + (cap - key_width) * 0.5f), std::round(y + 4.0f * s)}, theme.price, row.key.c_str());
					draw->AddText(font, TextSize * s, {std::round(x + keys + KeyGap * s), std::round(y + 3.0f * s)}, theme.text, row.action.c_str());
					y += RowHeight * s;
				}
				y += RowHeight * 0.3f * s;
			}
		}
	}

	ControlsPage& ControlsPage::Process()
	{
		return s_process_controls_page;
	}
} // namespace AVPE
