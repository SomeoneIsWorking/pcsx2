// Draws the PC mission HUD with ImGui. Fork-local.

#include "AVPE/MissionHudView.h"

#include "AVPE/KeyBindings.h"
#include "AVPE/MissionHudTheme.h"
#include "ImGui/ImGuiManager.h"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <optional>
#include <string>

namespace AVPE::MissionHudView
{
	namespace
	{
		constexpr ImU32 Green = IM_COL32(70, 190, 90, 255);
		constexpr ImU32 ReserveBlue = IM_COL32(80, 160, 230, 255);
		constexpr ImU32 BarBack = IM_COL32(40, 22, 22, 255);
		constexpr float Pi = 3.14159265f;
		constexpr std::array<const char*, 4> Stances{"Aggressive", "Defensive", "Stand Ground", "No Attack"};

		// A painter in design units around an origin.
		struct Painter
		{
			ImDrawList* draw;
			ImFont* font;
			const MissionHudTheme& t;
			float s;

			ImVec2 Size(const std::string& text, const float size) const
			{
				return font->CalcTextSizeA(size * s, FLT_MAX, 0.0f, text.c_str());
			}
			// align: 0 left, 0.5 middle, 1 right.
			void Text(const float x, const float y, const std::string& text, const float size, const ImU32 colour,
				const float align = 0.0f) const
			{
				draw->AddText(font, size * s, ImVec2(std::round(x - Size(text, size).x * align), std::round(y)), colour, text.c_str());
			}
			// As wide as the room allows.
			void FitText(const float x, const float y, const std::string& text, const float size, const float room,
				const ImU32 colour) const
			{
				const float width = Size(text, size).x;
				Text(x, y, text, width > room ? size * room / width : size, colour, 0.5f);
			}
			void Box(const DisplayRect& rect, const ImU32 fill, const ImU32 line, const float cut, const float width) const
			{
				const float c = cut * s;
				if (t.shape == MissionHudTheme::Shape::Bone)
				{
					draw->AddRectFilled({rect.left, rect.top}, {rect.right, rect.bottom}, fill, c * 1.8f);
					draw->AddRect({rect.left, rect.top}, {rect.right, rect.bottom}, line, c * 1.8f, width * s);
					return;
				}
				std::array<ImVec2, 8> points{{{rect.left + c, rect.top}, {rect.right, rect.top}, {rect.right, rect.bottom - c},
					{rect.right - c, rect.bottom}, {rect.left, rect.bottom}, {rect.left, rect.top + c}}};
				int count = 6;
				if (t.shape == MissionHudTheme::Shape::Blade)
				{
					points = {{{rect.left + c * 1.6f, rect.top}, {rect.right - c * 0.6f, rect.top}, {rect.right, rect.top + c * 1.6f}, {rect.right, rect.bottom - c * 0.6f},
						{rect.right - c * 1.6f, rect.bottom}, {rect.left + c * 0.6f, rect.bottom}, {rect.left, rect.bottom - c * 1.6f}, {rect.left, rect.top + c * 0.6f}}};
					count = 8;
				}
				draw->AddConvexPolyFilled(points.data(), count, fill);
				draw->AddPolyline(points.data(), count, line, width * s, ImDrawFlags_Closed);
			}
			// The picture fills its box but for the corners' room.
			bool Portrait(const DisplayRect& rect, const State& state, const u32 model, const u32 unit = 0, const bool dimmed = false) const
			{
				const ImTextureID picture = state.portrait ? state.portrait(model, unit) : ImTextureID_Invalid;
				if (picture == ImTextureID_Invalid)
					return false;
				draw->AddImage(picture, {rect.left, rect.top}, {rect.right, rect.bottom}, {0.0f, 0.0f}, {1.0f, 1.0f},
					dimmed ? IM_COL32(110, 110, 110, 255) : IM_COL32_WHITE);
				return true;
			}
			void Bar(const DisplayRect& rect, const float share, const std::optional<ImU32> color = std::nullopt) const
			{
				const float filled = std::clamp(share, 0.0f, 1.0f);
				draw->AddRectFilled({rect.left, rect.top}, {rect.right, rect.bottom}, BarBack);
				draw->AddRectFilled({rect.left, rect.top}, {rect.left + (rect.right - rect.left) * filled, rect.bottom},
					color.value_or(filled > 0.6f ? Green : filled > 0.3f ? t.accent :
																		   t.bad));
			}
		};

		// Order pictures, in design units around a middle.
		struct Icon
		{
			const Painter& p;
			ImVec2 middle;

			ImVec2 At(const float x, const float y) const { return {middle.x + x * p.s, middle.y + y * p.s}; }
			void Stroke(const float x0, const float y0, const float x1, const float y1, const ImU32 colour, const float width) const
			{
				p.draw->AddLine(At(x0, y0), At(x1, y1), colour, width * p.s);
			}
			void Arrow(const float x, const float y, const float angle, const float reach, const ImU32 colour, const float width) const
			{
				const float c = std::cos(angle);
				const float n = std::sin(angle);
				Stroke(x - c * reach, y - n * reach, x + c * reach * 0.4f, y + n * reach * 0.4f, colour, width);
				p.draw->AddTriangleFilled(At(x + c * reach, y + n * reach), At(x + c * reach * 0.2f - n * reach * 0.55f, y + n * reach * 0.2f + c * reach * 0.55f),
					At(x + c * reach * 0.2f + n * reach * 0.55f, y + n * reach * 0.2f - c * reach * 0.55f), colour);
			}
			void Aim(const float x, const float y, const float radius, const ImU32 colour) const
			{
				p.draw->AddCircle(At(x, y), radius * p.s, colour, 0, 2.5f * p.s);
				for (int side = 0; side < 4; side++)
				{
					const float c = std::cos(static_cast<float>(side) * Pi * 0.5f);
					const float n = std::sin(static_cast<float>(side) * Pi * 0.5f);
					Stroke(x + c * radius * 0.5f, y + n * radius * 0.5f, x + c * radius * 1.4f, y + n * radius * 1.4f, colour, 2.5f);
				}
			}
			void Shield(const float x, const float y, const float r, const ImU32 colour, const ImU32 fill) const
			{
				const std::array<ImVec2, 6> points{{At(x - r, y - r), At(x, y - r * 1.25f), At(x + r, y - r), At(x + r * 0.9f, y + r * 0.3f),
					At(x, y + r * 1.25f), At(x - r * 0.9f, y + r * 0.3f)}};
				p.draw->AddConvexPolyFilled(points.data(), static_cast<int>(points.size()), fill);
				p.draw->AddPolyline(points.data(), static_cast<int>(points.size()), colour, 2.5f * p.s, ImDrawFlags_Closed);
			}
			void Person(const float x, const float y, const float r, const ImU32 colour) const
			{
				p.draw->AddCircleFilled(At(x, y - r * 0.65f), r * 0.38f * p.s, colour);
				p.draw->AddRectFilled(At(x - r * 0.6f, y - r * 0.18f), At(x + r * 0.6f, y + r * 0.9f), colour, r * 0.35f * p.s);
			}
			void Ship(const float x, const float y, const float r, const ImU32 colour) const
			{
				const std::array<ImVec2, 6> hull{{At(x - r, y + r * 0.15f), At(x - r * 0.3f, y - r * 0.4f), At(x + r * 0.75f, y - r * 0.25f),
					At(x + r, y + r * 0.15f), At(x + r * 0.3f, y + r * 0.45f), At(x - r * 0.7f, y + r * 0.45f)}};
				p.draw->AddConvexPolyFilled(hull.data(), static_cast<int>(hull.size()), colour);
				Stroke(x - r * 0.5f, y - r * 0.6f, x + r * 0.6f, y - r * 0.6f, colour, 2.5f);
			}
			// What brings the reinforcements: a dropship, a pod or an egg.
			void Arrival(const float x, const float y, const float r, const ImU32 colour) const
			{
				switch (p.t.shape)
				{
					case MissionHudTheme::Shape::Plate:
						Ship(x, y, r, colour);
						return;
					case MissionHudTheme::Shape::Blade:
						p.draw->AddTriangleFilled(At(x - r * 0.5f, y - r * 0.2f), At(x + r * 0.5f, y - r * 0.2f), At(x, y + r * 0.9f), colour);
						p.draw->AddTriangleFilled(At(x - r * 0.5f, y - r * 0.2f), At(x, y - r * 0.55f), At(x + r * 0.5f, y - r * 0.2f), colour);
						for (const float side : {-0.45f, 0.0f, 0.45f})
							Stroke(x + side * r, y - r * 0.6f, x + side * r * 1.3f, y - r, colour, 2.0f);
						return;
					case MissionHudTheme::Shape::Bone:
						p.draw->AddEllipseFilled(At(x, y), {r * 0.55f * p.s, r * 0.8f * p.s}, colour);
						Stroke(x - r * 0.3f, y - r * 0.75f, x, y - r * 0.3f, p.t.panel, 2.0f);
						Stroke(x + r * 0.3f, y - r * 0.75f, x, y - r * 0.3f, p.t.panel, 2.0f);
						return;
				}
			}
			void Eye(const float r, const ImU32 colour) const
			{
				for (const float side : {-1.0f, 1.0f})
				{
					p.draw->AddBezierQuadratic(At(-r, 0.0f), At(0.0f, side * r * 1.3f), At(r, 0.0f), colour, 2.0f * p.s);
				}
				p.draw->AddCircleFilled(middle, r * 0.32f * p.s, colour);
			}
			void Tick(const float r, const ImU32 colour) const
			{
				Stroke(-r, 0.0f, -r * 0.2f, r * 0.8f, colour, 2.5f);
				Stroke(-r * 0.2f, r * 0.8f, r, -r * 0.8f, colour, 2.5f);
			}
			void Star(const float r, const ImU32 colour) const
			{
				for (int ray = 0; ray < 4; ray++)
				{
					const float c = std::cos(static_cast<float>(ray) * Pi * 0.25f) * r;
					const float n = std::sin(static_cast<float>(ray) * Pi * 0.25f) * r;
					Stroke(-c, -n, c, n, colour, 3.0f);
				}
			}

			void Draw(const HudCommand command) const
			{
				switch (command)
				{
					case HudCommand::Move:
						Arrow(0.0f, 0.0f, -Pi * 0.25f, 13.0f, Green, 4.0f);
						return;
					case HudCommand::Attack:
						Aim(0.0f, 0.0f, 9.5f, p.t.bad);
						return;
					case HudCommand::Patrol:
						Arrow(0.0f, -6.0f, 0.0f, 11.0f, p.t.lit, 3.0f);
						Arrow(0.0f, 7.0f, Pi, 11.0f, p.t.lit, 3.0f);
						return;
					case HudCommand::Follow:
						Person(-7.0f, 2.0f, 9.0f, p.t.dim);
						Person(6.0f, -1.0f, 11.0f, p.t.lit);
						return;
					case HudCommand::Waypoints:
						Stroke(-12.0f, 9.0f, -2.0f, -7.0f, p.t.lit, 2.5f);
						Stroke(-2.0f, -7.0f, 11.0f, 3.0f, p.t.lit, 2.5f);
						for (const ImVec2 point : {At(-12.0f, 9.0f), At(-2.0f, -7.0f), At(11.0f, 3.0f)})
							p.draw->AddCircleFilled(point, 3.8f * p.s, p.t.price);
						return;
					case HudCommand::Aggressive:
						Aim(-5.0f, 0.0f, 7.0f, p.t.bad);
						Arrow(10.0f, 0.0f, 0.0f, 7.0f, p.t.bad, 3.0f);
						return;
					case HudCommand::Defensive:
						Shield(0.0f, 0.0f, 10.0f, p.t.lit, IM_COL32(40, 90, 120, 255));
						return;
					case HudCommand::StandGround:
						Shield(0.0f, -3.0f, 8.0f, p.t.price, IM_COL32(90, 74, 30, 255));
						Stroke(-13.0f, 12.0f, 13.0f, 12.0f, p.t.price, 3.0f);
						return;
					case HudCommand::NoAttack:
						Aim(0.0f, 0.0f, 8.5f, p.t.dim);
						Stroke(-11.0f, 11.0f, 11.0f, -11.0f, p.t.bad, 3.0f);
						return;
					case HudCommand::Stop:
						p.draw->AddRectFilled(At(-8.5f, -8.5f), At(8.5f, 8.5f), p.t.bad, 2.0f * p.s);
						return;
					case HudCommand::Gather:
						for (const float x : {-9.0f, 0.0f, 9.0f})
							p.draw->AddCircleFilled(At(x, 9.0f), 3.5f * p.s, p.t.price);
						Arrow(0.0f, -4.0f, Pi * 0.5f, 10.0f, p.t.lit, 3.5f);
						return;
					case HudCommand::Special:
						Star(11.0f, p.t.accent);
						return;
					case HudCommand::ShiftedSpecial:
						Star(11.0f, p.t.lit);
						return;
					case HudCommand::Reinforce:
						Arrival(0.0f, 2.0f, 16.0f, p.t.lit);
						return;
				}
			}
		};

		bool IsStanceInForce(const MissionHudModel& model, const HudCommand command)
		{
			const u32 stance = static_cast<u32>(command) - static_cast<u32>(HudCommand::Aggressive);
			return command >= HudCommand::Aggressive && command <= HudCommand::NoAttack &&
			       std::ranges::all_of(model.units, [stance](const MissionHudUnit& unit) { return unit.stance == stance; });
		}

		// Along the bar's upper edge, in the margin above everything else.
		void DrawEdge(const Painter& p, const DisplayRect& bar)
		{
			const float s = p.s;
			switch (p.t.shape)
			{
				case MissionHudTheme::Shape::Plate:
					for (float x = bar.left + 24.0f * s; x < bar.right; x += 48.0f * s)
						p.draw->AddCircleFilled({x, bar.top + 5.0f * s}, 1.6f * s, p.t.line);
					return;
				case MissionHudTheme::Shape::Blade:
					for (float x = bar.left; x < bar.right; x += 26.0f * s)
						p.draw->AddTriangleFilled({x, bar.top}, {x + 20.0f * s, bar.top}, {x + 4.0f * s, bar.top + 7.0f * s}, p.t.line);
					return;
				case MissionHudTheme::Shape::Bone:
					for (float x = bar.left; x < bar.right; x += 22.0f * s)
					{
						p.draw->AddBezierQuadratic({x, bar.top + 1.0f * s}, {x + 11.0f * s, bar.top + 13.0f * s}, {x + 22.0f * s, bar.top + 1.0f * s}, p.t.line, 2.0f * s);
					}
					return;
			}
		}

		void DrawPanel(const Painter& p, const MissionHudLayout& layout)
		{
			// The guest draws the minimap itself, so the bar leaves that place open.
			const DisplayRect& bar = layout.bar;
			const DisplayRect& map = layout.minimap;
			p.draw->AddRectFilled({bar.left, bar.top}, {bar.right, map.top}, p.t.panel);
			p.draw->AddRectFilled({bar.left, map.bottom}, {bar.right, bar.bottom}, p.t.panel);
			p.draw->AddRectFilled({bar.left, map.top}, {map.left, map.bottom}, p.t.panel);
			p.draw->AddRectFilled({map.right, map.top}, {bar.right, map.bottom}, p.t.panel);
			p.draw->AddRect({map.left, map.top}, {map.right, map.bottom}, p.t.line, 0.0f, 1.5f * p.s);
			p.draw->AddLine({bar.left, bar.top}, {bar.right, bar.top}, p.t.line, 2.0f * p.s);
			DrawEdge(p, bar);
		}

		DisplayRect Inset(const DisplayRect& rect, const float by)
		{
			return {rect.left + by, rect.top + by, rect.right - by, rect.bottom - by};
		}

		void DrawGroupMarks(const Painter& p, const DisplayRect& tile, const MissionHudModel& model, const u32 handle)
		{
			const std::vector<u32> groups = model.GroupsOf(handle);
			const std::vector<DisplayRect> marks = MissionHudLayout::GroupMarks(tile, groups.size(), p.s);
			for (size_t index = 0; index < marks.size(); index++)
			{
				const DisplayRect& mark = marks[index];
				const float size = mark.bottom - mark.top;
				p.draw->AddRectFilled({mark.left, mark.top}, {mark.right - p.s, mark.bottom}, p.t.panel, 3.0f * p.s);
				p.Text((mark.left + mark.right) * 0.5f, mark.top + size * 0.02f, std::to_string(groups[index] + 1), size * 0.85f / p.s, p.t.lit, 0.5f);
			}
		}

		void DrawSelection(const Painter& p, const MissionHudLayout& layout, const MissionHudModel& model, const State& state, const HudTarget& hot)
		{
			if (model.units.empty())
				return;
			const float s = p.s;
			const DisplayRect& area = layout.selection;
			const MissionHudUnit& lead = model.units.front();
			if (model.units.size() == 1)
			{
				const std::string name = model.lead_name.empty() ? MissionHudLayout::UnitName(lead.vtable) : model.lead_name;
				const float side = area.bottom - area.top;
				const DisplayRect frame{area.left, area.top, area.left + side, area.bottom};
				p.Box(frame, p.t.cell, p.t.line, 5.0f, 1.5f);
				if (!p.Portrait(Inset(frame, 5.0f * s), state, lead.model, lead.object))
					Icon{p, {frame.left + side * 0.5f, frame.top + side * 0.5f}}.Person(0.0f, 0.0f, side * 0.28f / s, p.t.text);
				DrawGroupMarks(p, frame, model, lead.handle);
				const float left = frame.right + 12.0f * s;
				p.Text(left, area.top, name, 26.0f, p.t.lit);
				const float gap = 24.0f * s;
				const float width = std::min(230.0f * s, model.lead_reserve ? (area.right - left - gap) * 0.5f : area.right - left);
				const DisplayRect health{left, area.top + 40.0f * s, left + width, area.top + 50.0f * s};
				p.Bar(health, lead.max_health > 0.0f ? lead.health / lead.max_health : 0.0f);
				char text[32];
				std::snprintf(text, sizeof(text), "%.0f / %.0f", lead.health, lead.max_health);
				p.Text(left, area.top + 54.0f * s, text, 18.0f, p.t.text);
				if (const std::optional<MissionHudReserve>& reserve = model.lead_reserve)
				{
					const DisplayRect bar{health.right + gap, health.top, health.right + gap + width, health.bottom};
					p.Bar(bar, reserve->amount / reserve->most, ReserveBlue);
					std::snprintf(text, sizeof(text), "%.0f / %.0f", reserve->amount, reserve->most);
					p.Text(bar.left, area.top + 54.0f * s, text, 18.0f, p.t.text);
					p.Text(bar.left, area.top + 82.0f * s, reserve->label, 16.0f, p.t.price);
				}
				if (lead.stance < Stances.size())
					p.Text(left, area.top + 82.0f * s, Stances[lead.stance], 16.0f, p.t.price);
				return;
			}
			p.Text(area.left, area.top, std::to_string(model.units.size()) + " units", 18.0f, p.t.lit);
			for (size_t index = 0; index < layout.units.size() && index < model.units.size(); index++)
			{
				const DisplayRect& tile = layout.units[index];
				const MissionHudUnit& unit = model.units[index];
				const bool lit = hot == HudTarget{HudTarget::Kind::Unit, static_cast<u32>(index)};
				const float width = tile.right - tile.left;
				p.Box(tile, lit ? p.t.hot : p.t.cell, lit ? p.t.lit : p.t.line, 5.0f, 1.5f);
				const Icon icon{p, {(tile.left + tile.right) * 0.5f, tile.top + width * 0.42f}};
				const float inset = width * 0.13f;
				if (!p.Portrait({tile.left + inset, tile.top + 3.0f * s, tile.right - inset, tile.top + 3.0f * s + width - 2.0f * inset}, state, unit.model))
					icon.Person(0.0f, 0.0f, width * 0.26f / s, lit ? p.t.lit : p.t.text);
				DrawGroupMarks(p, tile, model, unit.handle);
				const float bar_top = tile.bottom - 8.0f * s;
				const float name_size = std::clamp(width / s / 6.0f, 10.5f, 14.0f);
				// The name ends above the bar, in the small tiles of a large selection too.
				p.FitText(icon.middle.x, std::min(tile.top + 3.0f * s + width * 0.75f, bar_top - (name_size * 1.2f + 1.0f) * s),
					MissionHudLayout::UnitName(unit.vtable), name_size, width * 0.92f, p.t.text);
				p.Bar({tile.left + 4.0f * s, bar_top, tile.right - 4.0f * s, tile.bottom - 4.0f * s},
					unit.max_health > 0.0f ? unit.health / unit.max_health : 0.0f);
			}
		}

		void DrawOrders(const Painter& p, const MissionHudLayout& layout, const MissionHudModel& model, const State& state,
			const HudTarget& hot)
		{
			for (const DisplayRect& cell : layout.cells)
				p.Box(cell, p.t.empty, p.t.empty_line, 5.0f, 1.0f);
			const auto commands = MissionHudLayout::Commands();
			for (u32 index = 0; index < commands.size(); index++)
			{
				const HudCommandInfo& info = commands[index];
				if (!MissionHudLayout::Offers(model, info.command))
					continue;
				const DisplayRect& cell = layout.Cell(info);
				const bool lit = hot == HudTarget{HudTarget::Kind::Order, index};
				const bool active = state.armed == info.command || IsStanceInForce(model, info.command);
				p.Box(cell, lit || active ? p.t.hot : p.t.cell, active ? p.t.accent : lit ? p.t.lit :
																					   p.t.line,
					5.0f, active ? 2.5f : 1.5f);
				Icon{p, {(cell.left + cell.right) * 0.5f + 2.0f * p.s, (cell.top + cell.bottom) * 0.5f + 3.0f * p.s}}.Draw(
					info.command);
				p.Text(cell.left + 6.0f * p.s, cell.top + 1.0f * p.s, KeyBindings::ShortLabel(KeyBindings::Process().KeyOf(KeyBindings::For(info.command))), 13.0f, p.t.text);
			}
		}

		// The units and upgrades on offer, in place of the orders.
		void DrawOffers(const Painter& p, const MissionHudLayout& layout, const MissionHudModel& model, const MissionHudShop& shop,
			const State& state, const HudTarget& hot)
		{
			const float s = p.s;
			const float cell_size = (layout.cells[0].bottom - layout.cells[0].top) / s;
			const bool large = cell_size > 60.0f;
			const float corner_text = large ? 15.0f : 12.0f;
			const float name_text = large ? 14.0f : 11.5f;
			const float name_room = name_text + 3.0f;
			for (const DisplayRect& cell : layout.cells)
			{
				if (cell.right > cell.left)
					p.Box(cell, p.t.empty, p.t.empty_line, 5.0f, 1.0f);
			}
			for (u32 index = 0; index < shop.items.size() && index < layout.cells.size(); index++)
			{
				const MissionHudShop::Item& item = shop.items[index];
				const DisplayRect& place = layout.cells[index];
				const DisplayRect& badge = layout.upgrades[index];
				const bool is_unit = item.good.IsUnit();
				const bool orders = shop.Orders(index);
				const bool upgrades = badge.right > badge.left;
				if (!is_unit && !upgrades)
					continue;
				const bool can_upgrade = upgrades && shop.CanUpgrade(model, index) == MissionHudShop::Refusal::None;
				const bool upgrade_lit = can_upgrade && hot == HudTarget{HudTarget::Kind::Upgrade, index};
				const bool can = orders ? shop.CanChoose(model, index) == MissionHudShop::Refusal::None : can_upgrade;
				const bool lit = orders ? can && hot == HudTarget{HudTarget::Kind::Offer, index} : upgrade_lit;
				const ImU32 ink = can ? p.t.text : p.t.dim;
				const bool dimmed = !can && !(item.upgraded && !orders);
				const bool corner = orders && upgrades;
				p.Box(place, lit ? p.t.hot : can ? p.t.cell : p.t.empty, lit ? p.t.lit : can ? p.t.line : p.t.empty_line, 5.0f, 1.5f);
				const Icon icon{p, {(place.left + place.right) * 0.5f, (place.top + place.bottom) * 0.5f}};
				const float side = place.bottom - place.top - (name_room + 1.0f) * s;
				const float portrait_left = corner ? place.left + 2.0f * s : (place.left + place.right - side) * 0.5f;
				if (is_unit && !p.Portrait({portrait_left, place.top + 2.0f * s, portrait_left + side, place.top + 2.0f * s + side}, state, item.Model(), 0, dimmed))
					icon.Person(corner ? -7.0f : 0.0f, 0.0f, cell_size / 6.0f, ink);
				else if (!is_unit)
					icon.Eye(cell_size / 5.0f, can ? p.t.lit : p.t.dim);
				p.Text(place.left + 6.0f * s, place.top + 1.0f * s, std::string(1, MissionHudLayout::CellKey(index)), corner_text, ink);
				if (orders || upgrades)
					p.Text(place.right - 4.0f * s, place.top + 1.0f * s, std::to_string(orders ? item.cost : item.upgrade_cost), corner_text, can ? p.t.price : p.t.dim, 1.0f);
				else if (item.upgraded)
					Icon{p, {place.right - 13.0f * s, place.top + 13.0f * s}}.Tick(5.0f, Green);
				p.FitText(icon.middle.x, place.bottom - name_room * s, is_unit ? item.good.name : item.good.upgrade_name, name_text, place.right - place.left - 6.0f * s, dimmed ? p.t.dim : p.t.text);
				if (corner)
				{
					const DisplayRect box{badge.left, badge.top, badge.right - 3.0f * s, badge.bottom - name_room * s};
					const Icon arrow{p, {(box.left + box.right) * 0.5f, (box.top + box.bottom) * 0.5f}};
					arrow.Arrow(0.0f, 0.5f, -Pi * 0.5f, cell_size / 8.0f, upgrade_lit ? p.t.lit : can_upgrade ? Green : p.t.dim, 3.0f);
				}
			}
		}

		// What will be sent, in place of the selection.
		void DrawChosen(const Painter& p, const MissionHudLayout& layout, const MissionHudModel& model, const MissionHudShop& shop,
			const State& state, const HudTarget& hot)
		{
			const float s = p.s;
			const DisplayRect& area = layout.selection;
			p.Text(area.left, area.top, MissionHudLayout::Shop(model.faction).title, 18.0f, p.t.lit);
			const auto button = [&](const DisplayRect& place, const HudTarget::Kind kind, const bool enabled, const char* const text, const char* const key) {
				const bool lit = enabled && hot.kind == kind;
				p.Box(place, lit ? p.t.hot : enabled ? p.t.cell : p.t.empty, lit ? p.t.lit : enabled ? p.t.line : p.t.empty_line, 5.0f, 1.5f);
				const float y = (place.top + place.bottom) * 0.5f;
				p.Text(place.left + 12.0f * s, y - 10.0f * s, text, 17.0f, enabled ? p.t.text : p.t.dim);
				p.Text(place.right - 9.0f * s, y - 8.0f * s, key, 13.0f, enabled ? p.t.price : p.t.dim, 1.0f);
			};
			button(layout.close, HudTarget::Kind::Close, true, "Close", "Esc");
			if (shop.upgrades_only)
			{
				p.Text(area.left, area.top + 30.0f * s, MissionHudLayout::Shop(model.faction).hint, 15.0f, p.t.dim);
				return;
			}
			const MissionHudShop::Refusal refusal = shop.CanSend(model);
			const bool can = refusal == MissionHudShop::Refusal::None;
			const std::string total = shop.chosen.empty() ? "" : std::to_string(shop.chosen.size()) + " of " + std::to_string(MissionHudShop::MostUnits) + "   " + std::to_string(shop.Cost()) + " credits";
			p.Text(layout.chosen.back().right, area.top + 1.0f * s, total, 16.0f, p.t.price, 1.0f);
			for (u32 place = 0; place < layout.chosen.size(); place++)
			{
				const DisplayRect& slot = layout.chosen[place];
				const bool used = place < shop.chosen.size();
				const bool lit = used && hot == HudTarget{HudTarget::Kind::Chosen, place};
				p.Box(slot, lit ? p.t.hot : used ? p.t.cell : p.t.empty, lit ? p.t.lit : used ? p.t.line : p.t.empty_line, 5.0f, 1.5f);
				if (!used)
					continue;
				const float width = slot.right - slot.left;
				const Icon icon{p, {(slot.left + slot.right) * 0.5f, slot.top + width * 0.42f}};
				const float inset = width * 0.13f;
				if (!p.Portrait({slot.left + inset, slot.top + 2.0f * s, slot.right - inset, slot.top + 2.0f * s + width - 2.0f * inset}, state, shop.items[shop.chosen[place]].Model()))
					icon.Person(0.0f, 0.0f, width * 0.24f / s, lit ? p.t.lit : p.t.text);
				p.FitText(icon.middle.x, slot.bottom - 18.0f * s, shop.items[shop.chosen[place]].good.name, 14.0f, width * 0.92f, p.t.text);
			}
			button(layout.send, HudTarget::Kind::Send, can, "Send", "Enter");
			if (refusal == MissionHudShop::Refusal::Underway)
				p.Text(layout.close.right + 12.0f * s, layout.close.top + 9.0f * s, MissionHudShop::Explain(refusal), 14.0f, p.t.accent);
		}

		void DrawResources(const Painter& p, const MissionHudLayout& layout, const MissionHudModel& model)
		{
			const float s = p.s;
			const DisplayRect& area = layout.resources;
			const float row = (area.bottom - area.top - 8.0f * s) / 3.0f;
			std::array<std::string, 3> values;
			char text[32];
			std::snprintf(text, sizeof(text), "%.0f", model.credits);
			values[0] = text;
			values[1] = std::to_string(model.unit_count) + " / " + std::to_string(model.unit_cap);
			if (model.dropship_seconds >= 0.0f)
			{
				const int seconds = static_cast<int>(std::ceil(model.dropship_seconds));
				std::snprintf(text, sizeof(text), "%d:%02d", seconds / 60, seconds % 60);
				values[2] = text;
			}
			for (size_t index = 0; index < values.size(); index++)
			{
				const float top = area.top + static_cast<float>(index) * (row + 4.0f * s);
				const DisplayRect box{area.left, top, area.right, top + row};
				const bool used = !values[index].empty();
				p.Box(box, used ? p.t.cell : p.t.empty, used ? p.t.line : p.t.empty_line, 5.0f, 1.0f);
				if (!used)
					continue;
				const Icon icon{p, {box.left + 17.0f * s, (box.top + box.bottom) * 0.5f}};
				if (index == 0)
				{
					p.draw->AddCircleFilled(icon.middle, 8.0f * s, p.t.price);
					p.draw->AddCircle(icon.middle, 5.0f * s, p.t.panel, 0, 1.5f * s);
				}
				else if (index == 1)
					icon.Person(0.0f, 0.0f, 10.0f, p.t.lit);
				else
					icon.Arrival(0.0f, 1.0f, 11.0f, p.t.lit);
				p.Text(box.right - 7.0f * s, icon.middle.y - 10.0f * s, values[index], 17.0f, p.t.text, 1.0f);
			}
		}

		void DrawGroups(const Painter& p, const MissionHudLayout& layout, const MissionHudModel& model, const HudTarget& hot)
		{
			for (size_t group = 0; group < layout.groups.size(); group++)
			{
				const DisplayRect& tab = layout.groups[group];
				if (tab.right <= tab.left)
					continue;
				const bool lit = hot == HudTarget{HudTarget::Kind::Group, static_cast<u32>(group)};
				const bool selected = model.IsSelected(static_cast<u32>(group));
				p.Box(tab, lit || selected ? p.t.hot : p.t.panel, selected ? p.t.accent : lit ? p.t.lit :
																								p.t.line,
					5.0f, selected ? 2.5f : 1.5f);
				const float y = (tab.top + tab.bottom) * 0.5f;
				p.Text(tab.left + 10.0f * p.s, y - 10.0f * p.s, std::to_string(group + 1), 16.0f, p.t.lit);
				Icon{p, {tab.right - 36.0f * p.s, y}}.Person(0.0f, 0.0f, 8.0f, p.t.dim);
				p.Text(tab.right - 9.0f * p.s, y - 9.0f * p.s, std::to_string(model.groups[group].size()), 14.0f, p.t.text, 1.0f);
			}
		}

		struct Hint
		{
			std::string title;
			std::string corner;
			std::string text;
			// Why it cannot be had now.
			std::string refusal;
		};

		std::string Counted(const u32 count, const char* const one)
		{
			return std::to_string(count) + " " + one + (count == 1 ? "" : "s");
		}

		std::optional<Hint> HintFor(const MissionHudModel& model, const MissionHudShop& shop, const HudTarget& hot)
		{
			if (hot.kind == HudTarget::Kind::Order)
			{
				const HudCommandInfo& info = MissionHudLayout::Commands()[hot.index];
				const std::string key = KeyBindings::Process().LabelOf(info.command);
				if (info.command == HudCommand::Reinforce)
				{
					const HudSpecialInfo own = MissionHudLayout::Shop(model.faction);
					return Hint{own.title, key, own.hint};
				}
				if (info.command == HudCommand::Gather)
					return Hint{info.title, key, MissionHudLayout::GatherHint(model.faction)};
				const bool shifted = info.command == HudCommand::ShiftedSpecial;
				if (!shifted && info.command != HudCommand::Special)
					return Hint{info.title, key, info.hint};
				const HudSpecialInfo& own = *MissionHudSpecials::Find(model, shifted);
				const u32 cost = shifted ? model.shifted_special_cost : model.special_cost;
				return Hint{own.title, key + (cost == 0 ? "" : "   " + Counted(cost, "credit")), own.hint};
			}
			if (hot.kind != HudTarget::Kind::Offer && hot.kind != HudTarget::Kind::Upgrade)
				return std::nullopt;
			const bool upgrade = hot.kind == HudTarget::Kind::Upgrade;
			const MissionHudShop::Item& item = shop.items[hot.index];
			const MissionHudShop::Refusal refusal = upgrade ? shop.CanUpgrade(model, hot.index) : shop.CanChoose(model, hot.index);
			const MissionHudGood& good = item.good;
			if (!upgrade)
			{
				if (!shop.Orders(hot.index))
					return Hint{good.name, "", good.description, MissionHudShop::Explain(refusal)};
				return Hint{good.name, Counted(item.cost, "credit") + (item.supply < 2 ? "" : ", " + Counted(item.supply, "place")),
					good.description, MissionHudShop::Explain(refusal)};
			}
			return Hint{good.IsUnit() ? good.name + " upgrade: " + good.upgrade_name : good.upgrade_name,
				(shop.Orders(hot.index) ? std::string("Shift+") + MissionHudLayout::CellKey(hot.index) + "   " : "") + Counted(item.upgrade_cost, "credit"),
				good.upgrade_description, MissionHudShop::Explain(refusal)};
		}

		void DrawHint(const Painter& p, const MissionHudLayout& layout, const Hint& hint)
		{
			const float s = p.s;
			constexpr float LongestLine = 420.0f;
			constexpr float TextSize = 14.0f;
			const ImVec2 text = p.font->CalcTextSizeA(TextSize * s, FLT_MAX, LongestLine * s, hint.text.c_str());
			const float width = std::max({text.x, p.Size(hint.refusal, TextSize).x, p.Size(hint.title, 18.0f).x + p.Size(hint.corner, 16.0f).x + 20.0f * s}) + 24.0f * s;
			const float refusal_height = hint.refusal.empty() ? 0.0f : 18.0f * s;
			const float right = layout.resources.right;
			const float bottom = layout.bar.top - 8.0f * s;
			const DisplayRect box{right - width, bottom - text.y - refusal_height - 38.0f * s, right, bottom};
			p.Box(box, p.t.hint, p.t.lit, 6.0f, 1.5f);
			p.Text(box.left + 12.0f * s, box.top + 6.0f * s, hint.title, 18.0f, p.t.lit);
			p.Text(box.right - 12.0f * s, box.top + 7.0f * s, hint.corner, 16.0f, p.t.price, 1.0f);
			p.draw->AddText(p.font, TextSize * s, {std::round(box.left + 12.0f * s), std::round(box.top + 30.0f * s)}, p.t.text, hint.text.c_str(), nullptr, LongestLine * s);
			p.Text(box.left + 12.0f * s, bottom - 24.0f * s, hint.refusal, TextSize, p.t.bad);
		}

		void DrawDrag(const Painter& p, const DisplayRect& drag, const MissionHudLayout& layout)
		{
			const float smallest = 6.0f * p.s;
			if (drag.right - drag.left < smallest && drag.bottom - drag.top < smallest)
				return;
			const ImVec2 corner(drag.right, std::min(drag.bottom, layout.bar.top));
			p.draw->AddRectFilled({drag.left, drag.top}, corner, IM_COL32(70, 190, 90, 36));
			p.draw->AddRect({drag.left, drag.top}, corner, IM_COL32(110, 240, 130, 255), 0.0f, 1.5f * p.s);
		}

		// The guest's own cursor is not drawn.
		void DrawCursor(const Painter& p, const NormalizedPoint& at, const HudTarget& hot, const MissionHudModel& model, const State& state)
		{
			const float s = p.s;
			const bool on_world = hot.kind == HudTarget::Kind::None;
			const bool attacks = on_world && !model.units.empty() &&
			                     (state.armed == HudCommand::Attack || (!state.armed.has_value() && model.on_enemy));
			if (attacks)
			{
				Icon{p, {at.x, at.y}}.Aim(0.0f, 0.0f, 11.0f, p.t.bad);
				return;
			}
			const auto point = [&at, s](const float x, const float y) { return ImVec2(at.x + x * s, at.y + y * s); };
			const std::array<ImVec2, 4> outline{{point(0.0f, 0.0f), point(17.0f, 16.0f), point(7.5f, 16.5f), point(0.0f, 24.0f)}};
			p.draw->AddConcavePolyFilled(outline.data(), static_cast<int>(outline.size()), p.t.text);
			p.draw->AddPolyline(outline.data(), static_cast<int>(outline.size()), p.t.panel, 1.8f * s, ImDrawFlags_Closed);
			if (on_world && state.armed.has_value())
				Icon{p, {at.x + 30.0f * s, at.y + 28.0f * s}}.Draw(*state.armed);
		}
	} // namespace

	void Render(const MissionHudLayout& layout, const MissionHudModel& model, const MissionHudShop& shop, const State& state)
	{
		const Painter p{ImGui::GetBackgroundDrawList(), ImGuiManager::GetStandardFont(), MissionHudTheme::Of(model.faction), layout.scale};
		const HudTarget hot = state.cursor.has_value() ? layout.At(state.cursor->x, state.cursor->y, model) : HudTarget{};
		if (state.drag.has_value())
			DrawDrag(p, *state.drag, layout);
		DrawPanel(p, layout);
		DrawGroups(p, layout, model, hot);
		if (shop.open)
		{
			DrawChosen(p, layout, model, shop, state, hot);
			DrawOffers(p, layout, model, shop, state, hot);
		}
		else
		{
			DrawSelection(p, layout, model, state, hot);
			DrawOrders(p, layout, model, state, hot);
		}
		DrawResources(p, layout, model);
		if (const std::optional<Hint> hint = HintFor(model, shop, hot))
			DrawHint(p, layout, *hint);
		if (state.cursor.has_value())
			DrawCursor(p, *state.cursor, hot, model, state);
	}
} // namespace AVPE::MissionHudView
