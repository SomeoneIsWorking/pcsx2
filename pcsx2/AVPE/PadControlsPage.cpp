// The Controls page for a controller. Fork-local.

#include "AVPE/PadControlsPage.h"

#include "AVPE/ControlsPage.h"
#include "AVPE/MenuPage.h"
#include "AVPE/MissionHudModel.h"
#include "AVPE/MissionHudTheme.h"
#include "AVPE/NativeDrawnItems.h"
#include "AVPE/NativePromptPlacement.h"
#include "ImGui/ImGuiManager.h"

#include "imgui.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <span>

namespace AVPE
{
	namespace
	{
		// In the units of MenuPage. The game's three layouts stand below it.
		constexpr float Width = 900.0f;
		constexpr float Bottom = 486.0f;
		constexpr float RowHeight = 37.0f;
		constexpr float FirstRow = 14.0f;
		constexpr float ButtonHeight = 30.0f;
		constexpr float ButtonWidth = 40.0f;
		constexpr float StartWidth = 74.0f;
		constexpr float TextGap = 14.0f;
		constexpr float TextSize = 19.0f;
		constexpr float AdviceSize = 15.0f;
		constexpr float AdviceHeight = 30.0f;

		constexpr const char* Advice = "Three layouts to choose from: this is the one lit below.";

		constexpr u32 LongestText = 600;
		constexpr char Across = '\a';
		constexpr char Down = '\v';
		constexpr size_t PlaceDigits = 3;

		using Control = PadControlsPage::Control;
		using Stick = PadControlsPage::Stick;

		// How far down the page a button's line ends.
		struct Place
		{
			float y;
			Control control;
		};
		const std::array<Place, 7> LeftSide{{{125.0f, {PadButton::L2, {}}}, {155.0f, {PadButton::L1, {}}}, {208.0f, {PadButton::Up, {}}},
			{228.0f, {PadButton::Left, {}}}, {248.0f, {PadButton::Down, {}}}, {268.0f, {PadButton::Right, {}}}, {326.0f, {{}, Stick::Left}}}};
		const std::array<Place, 6> RightSide{{{125.0f, {PadButton::R2, {}}}, {155.0f, {PadButton::R1, {}}}, {180.0f, {PadButton::Square, {}}},
			{205.0f, {PadButton::Triangle, {}}}, {230.0f, {PadButton::Circle, {}}}, {255.0f, {PadButton::Cross, {}}}}};
		// Those under the pad, from the right stick and the button that pauses.
		constexpr float RightFrom = 400.0f;
		constexpr float MiddleFrom = 260.0f;
		constexpr float PauseFrom = 345.0f;
		constexpr float PressedFrom = 385.0f;

		Control Nearest(const std::span<const Place> places, const float y)
		{
			return std::ranges::min_element(places, {}, [y](const Place& place) { return std::abs(place.y - y); })->control;
		}

		Control ControlAt(const float x, const float y)
		{
			if (x >= RightFrom)
				return Nearest(RightSide, y);
			if (x >= MiddleFrom)
				return {{}, y < PressedFrom ? Stick::Right : Stick::RightDown};
			return y < PauseFrom ? Nearest(LeftSide, y) : Control{};
		}

		std::optional<float> TakeNumber(std::string_view* const text)
		{
			int number = 0;
			const char* const end = text->data() + std::min(PlaceDigits, text->size());
			if (std::from_chars(text->data(), end, number).ptr != end || end == text->data())
				return std::nullopt;
			text->remove_prefix(PlaceDigits);
			return static_cast<float>(number);
		}

		std::string_view Trim(std::string_view text)
		{
			constexpr std::string_view Blank = " \n\r\t";
			const size_t first = text.find_first_not_of(Blank);
			if (first == std::string_view::npos)
				return {};
			text.remove_prefix(first);
			return text.substr(0, text.find_last_not_of(Blank) + 1);
		}

		PadControlsPage s_process_page;
	} // namespace

	PadControlsPage::Columns PadControlsPage::Read(std::string_view text)
	{
		Columns columns;
		float x = 0.0f;
		float y = 0.0f;
		while (!text.empty())
		{
			if (text.front() == Across || text.front() == Down)
			{
				float& place = text.front() == Across ? x : y;
				text.remove_prefix(1);
				const std::optional<float> number = TakeNumber(&text);
				if (!number.has_value())
					return {};
				place = *number;
				continue;
			}
			const std::string_view piece = text.substr(0, text.find_first_of("\a\v"));
			text.remove_prefix(piece.size());
			// The second line of one says which button it is.
			const std::string_view action = Trim(Trim(piece).substr(0, Trim(piece).find('\n')));
			if (action.empty() || action.front() == '(')
				continue;
			const Control control = ControlAt(x, y);
			const bool side = control.button.has_value();
			columns[!side ? 2 : x >= RightFrom ? 1 :
												 0]
				.push_back({control, std::string(action)});
		}
		return columns;
	}

	void PadControlsPage::Step(const NativeInputCallbacks::Access& read, const u32 menu, const bool controller)
	{
		m_hidden.clear();
		u32 vtable = 0;
		u32 address = 0;
		std::string text;
		if (controller && menu != 0 && read.is_object(menu) && read.word(menu, &vtable) && vtable == ControlsPage::MenuVtable &&
			read.word(menu + NativePromptPlacement::ItemTextOffset, &address) && address != 0)
		{
			text = MissionHudModel::ReadText(read, address, LongestText);
		}
		if (text != m_text)
		{
			std::optional<Columns> columns;
			if (!text.empty())
				columns = Read(text);
			if (columns.has_value() && std::ranges::all_of(*columns, &std::vector<Row>::empty))
				columns.reset();
			m_text = std::move(text);
			std::lock_guard lock(m_mutex);
			m_columns = std::move(columns);
		}
		// Only this thread changes it.
		if (!m_columns.has_value())
			return;
		m_hidden.insert(menu + NativeDrawnItems::LabelNodeOffset);
		u32 item = 0;
		read.word(menu + MissionHudModel::FirstChildOffset, &item);
		for (u32 seen = 0; seen < ControlsPage::MaxItems && read.is_object(item); seen++)
		{
			if (!read.word(item, &vtable))
				return;
			if (vtable == Symbol::__vt__9GMenuItem)
				MenuPage::Hide(read, item, &m_hidden);
			if (!read.word(item + MissionHudModel::NextSiblingOffset, &item))
				return;
		}
	}

	void PadControlsPage::Render(const DisplayRect& display) const
	{
		std::optional<Columns> columns;
		{
			std::lock_guard lock(m_mutex);
			columns = m_columns;
		}
		if (!columns.has_value())
			return;
		const MenuPage page(display, Width, Bottom);
		const float s = page.s;
		const MissionHudTheme& theme = MissionHudTheme::Of(HudFaction::Marines);
		const PadFamily family = PadButtons::Family();
		ImDrawList* const draw = ImGui::GetBackgroundDrawList();
		ImFont* const font = ImGuiManager::GetStandardFont();
		page.DrawFrame(draw, theme);
		for (size_t column = 0; column < columns->size(); column++)
		{
			const float column_width = (Width - 2.0f * MenuPage::Margin) / static_cast<float>(columns->size());
			const float left = page.area.left + (MenuPage::Margin + column_width * static_cast<float>(column)) * s;
			// The last one names the button that pauses, which takes more room.
			const float width = column + 1 == columns->size() ? StartWidth : ButtonWidth;
			float y = page.area.top + FirstRow * s;
			for (const Row& row : (*columns)[column])
			{
				const float half = (row.control.button.has_value() || !row.control.stick.has_value() ? width : ButtonHeight) * 0.5f;
				const float middle = left + width * 0.5f * s;
				const DisplayRect place{middle - half * s, y, middle + half * s, y + ButtonHeight * s};
				if (row.control.button.has_value())
					PadButtons::Draw(draw, place, *row.control.button, family);
				else if (row.control.stick.has_value())
					PadButtons::DrawStick(draw, place, *row.control.stick == Stick::Left, *row.control.stick == Stick::RightDown);
				else
					PadButtons::DrawStart(draw, place, family);
				page.Text(draw, font, left + (width + TextGap) * s, y + (ButtonHeight - TextSize) * 0.5f * s, TextSize, theme.text, row.action);
				y += RowHeight * s;
			}
		}
		page.Text(draw, font, page.area.left + MenuPage::Margin * s, page.area.bottom - AdviceHeight * s, AdviceSize, theme.dim, Advice);
	}

	PadControlsPage& PadControlsPage::Process()
	{
		return s_process_page;
	}
} // namespace AVPE
