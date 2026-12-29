// Draws the PC mission HUD with ImGui. Fork-local.

#include "AVPE/MissionHudView.h"

#include "AVPE/GameCursor.h"

#include "AVPE/KeyBindings.h"
#include "AVPE/MissionHudSpecials.h"
#include "AVPE/MissionHudTheme.h"
#include "AVPE/SvgArt.h"
#include "ImGui/ImGuiManager.h"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace AVPE::MissionHudView
{
	namespace
	{
		constexpr ImU32 Green = IM_COL32(70, 190, 90, 255);
		constexpr ImU32 ReserveBlue = IM_COL32(80, 160, 230, 255);
		constexpr ImU32 StepBack = IM_COL32(38, 30, 28, 255);
		constexpr ImU32 StripBack = IM_COL32(0, 0, 0, 150);
		constexpr float Pi = 3.14159265f;
		constexpr std::array<const char*, 4> Stances{"Aggressive", "Defensive", "Stand Ground", "No Attack"};

		// How a box answers now. The names are those of its drawings.
		struct Look
		{
			// Hovered and held apply only to what can be used.
			static const char* Of(const bool usable, const bool hot, const bool held, const bool in_force = false)
			{
				if (!usable)
					return "barred";
				if (in_force)
					return hot ? "lit-hover" : "lit";
				return !hot ? "plain" : held ? "press" :
				                               "hover";
			}
		};

		// A painter in design units around an origin.
		struct Painter
		{
			ImDrawList* draw;
			ImFont* font;
			const MissionHudTheme& t;
			float s;
			// What the cursor is on, and what the button went down on.
			HudTarget hot;
			HudTarget held;

			bool IsHot(const HudTarget& target) const { return hot == target; }
			bool IsHeld(const HudTarget& target) const { return held == target && hot == target; }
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
			// In one line when it has the room, else broken at the last space.
			std::vector<std::string> Lines(const std::string& text, const float size, const float room) const
			{
				const size_t space = text.rfind(' ');
				if (Size(text, size).x <= room || space == std::string::npos)
					return {text};
				return {text.substr(0, space), text.substr(space + 1)};
			}
			std::string Art(const std::string& name) const { return std::string("hud/") + t.folder + "/" + name; }
			void Box(const DisplayRect& place, const std::string& name) const { SvgArt::Process().DrawBox(draw, Art(name), place, s); }
			void Order(const DisplayRect& place, const HudTarget& target, const bool usable = true, const bool in_force = false) const
			{
				Box(place, std::string("box-") + Look::Of(usable, IsHot(target), IsHeld(target), in_force));
			}
			// A unit's picture on lit ground, over the whole place but for `strip` below, where its name goes. Its frame
			// is drawn over it. Without a picture there is a person.
			// `strip` is left free below the picture, `beside` at its right.
			void Portrait(const DisplayRect& place, const float strip, const State& state, const u32 model, const u32 unit, const HudTarget& target,
				const bool usable = true, const float beside = 0.0f) const;
			// Ten steps, none for nothing and the last only for all.
			void Steps(const DisplayRect& place, const float share, const std::optional<ImU32> colour = std::nullopt) const
			{
				constexpr int Count = 10;
				const float gap = std::max(1.0f, std::round(1.2f * s));
				const float filled = std::clamp(share, 0.0f, 1.0f);
				const int lit = static_cast<int>(std::ceil(filled * static_cast<float>(Count) - 0.001f));
				const float width = (place.right - place.left + gap) / static_cast<float>(Count);
				const ImU32 fill = colour.value_or(filled > 0.6f ? Green : filled > 0.3f ? t.price :
																						   t.bad);
				for (int step = 0; step < Count; step++)
				{
					const float left = std::round(place.left + static_cast<float>(step) * width);
					const float right = std::round(place.left + static_cast<float>(step + 1) * width) - gap;
					draw->AddRectFilled({left, std::round(place.top)}, {std::max(right, left + 1.0f), std::round(place.bottom)}, step < lit ? fill : StepBack);
				}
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

		void Painter::Portrait(const DisplayRect& place, const float strip, const State& state, const u32 model, const u32 unit, const HudTarget& target,
			const bool usable, const float beside) const
		{
			// The guest leaves this share of a picture's lower end empty.
			constexpr float PictureEdge = 0.085f;
			const float edge = 2.0f * s;
			const ImU32 tint = usable ? IM_COL32_WHITE : IM_COL32(105, 105, 105, 255);
			const DisplayRect room{place.left + edge, place.top + edge, place.right - beside - edge, place.bottom - strip};
			// In a tall place the picture is cut at its sides.
			constexpr float LargestCut = 1.3f;
			const float side = std::min((room.right - room.left) * LargestCut, room.bottom - room.top);
			draw->PushClipRect({room.left, room.top}, {room.right, room.bottom}, true);
			const float middle = (room.left + room.right) * 0.5f;
			const ImVec4 ground = ImGui::ColorConvertU32ToFloat4(t.ground);
			const float shade = usable ? 1.0f : 105.0f / 255.0f;
			draw->AddRectFilled({place.left, place.top}, {place.right, place.bottom}, ImGui::GetColorU32({ground.x * shade, ground.y * shade, ground.z * shade, 1.0f}));
			const ImTextureID picture = state.portrait ? state.portrait(model, unit) : ImTextureID_Invalid;
			if (picture != ImTextureID_Invalid)
				draw->AddImage(picture, {middle - side * 0.5f, room.bottom - side}, {middle + side * 0.5f, room.bottom}, {PictureEdge * 0.5f, 0.0f}, {1.0f - PictureEdge * 0.5f, 1.0f - PictureEdge}, tint);
			else
				Icon{*this, {middle, (room.top + room.bottom) * 0.5f}}.Person(0.0f, 0.0f, side * 0.3f / s, usable ? t.text : t.dim);
			draw->PopClipRect();
			if (const SvgArt::Picture* const cover = SvgArt::Process().Find(Art("tile-shade"), s))
				draw->AddImage(cover->texture, {place.left, place.top}, {place.right, place.bottom});
			if (strip > 0.0f)
				draw->AddRectFilled({place.left, place.bottom - strip}, {place.right, place.bottom}, StripBack);
			if (beside > 0.0f)
				draw->AddRectFilled({place.right - beside, place.top}, {place.right, place.bottom}, StripBack);
			Box(place, std::string("tile-") + (usable && IsHeld(target) ? "press" : usable && IsHot(target) ? "hover" :
																											  "plain"));
		}

		bool IsStanceInForce(const MissionHudModel& model, const HudCommand command)
		{
			const u32 stance = static_cast<u32>(command) - static_cast<u32>(HudCommand::Aggressive);
			return command >= HudCommand::Aggressive && command <= HudCommand::NoAttack &&
			       std::ranges::all_of(model.units, [stance](const MissionHudUnit& unit) { return unit.stance == stance; });
		}

		// The caps, what repeats between them, and the well.
		void DrawFrame(const Painter& p, const MissionHudLayout& layout, const bool wide_grid)
		{
			SvgArt& art = SvgArt::Process();
			const DisplayRect& bar = layout.bar;
			const DisplayRect& map = layout.minimap;
			const DisplayRect& room = layout.map_room;
			const float bottom = std::round(bar.bottom);
			if (const SvgArt::Picture* const middle = art.Find(p.Art("middle"), p.s))
			{
				const float end = std::round(layout.cells[0].left);
				const float top = bottom - static_cast<float>(middle->height);
				p.draw->PushClipRect({bar.left, top}, {end, bottom});
				for (float x = std::round(room.right + 2.0f * p.s); x < end; x += static_cast<float>(middle->width))
					p.draw->AddImage(middle->texture, {x, top}, {x + static_cast<float>(middle->width), bottom});
				p.draw->PopClipRect();
			}
			// The guest draws the minimap itself, in whole pixels of its own, so the left cap leaves its room open.
			p.draw->AddRectFilled({room.left, room.top}, {room.right, map.top}, IM_COL32_BLACK);
			p.draw->AddRectFilled({room.left, map.bottom}, {room.right, room.bottom}, IM_COL32_BLACK);
			p.draw->AddRectFilled({room.left, map.top}, {map.left, map.bottom}, IM_COL32_BLACK);
			p.draw->AddRectFilled({map.right, map.top}, {room.right, map.bottom}, IM_COL32_BLACK);
			if (const SvgArt::Picture* const cap = art.Find(p.Art("left"), p.s))
			{
				const float left = std::round(bar.left);
				p.draw->AddImage(cap->texture, {left, bottom - static_cast<float>(cap->height)}, {left + static_cast<float>(cap->width), bottom});
			}
			if (const SvgArt::Picture* const cap = art.Find(p.Art(wide_grid ? "right-shop" : "right"), p.s))
			{
				const float right = std::round(bar.right);
				p.draw->AddImage(cap->texture, {right - static_cast<float>(cap->width), bottom - static_cast<float>(cap->height)}, {right, bottom});
			}
			p.Box(layout.well, "well");
		}

		void DrawGroupMarks(const Painter& p, const DisplayRect& tile, const MissionHudModel& model, const u32 handle)
		{
			const std::vector<u32> groups = model.GroupsOf(handle);
			const std::vector<DisplayRect> marks = MissionHudLayout::GroupMarks(tile, groups.size(), p.s);
			for (size_t index = 0; index < marks.size(); index++)
			{
				const DisplayRect& mark = marks[index];
				const float size = mark.bottom - mark.top;
				p.draw->AddRectFilled({mark.left, mark.top}, {mark.right - p.s, mark.bottom}, IM_COL32(0, 0, 0, 130), 3.0f * p.s);
				p.Text((mark.left + mark.right) * 0.5f, mark.top + size * 0.02f, std::to_string(groups[index] + 1), size * 0.85f / p.s, p.t.accent, 0.5f);
			}
		}

		void DrawSelection(const Painter& p, const MissionHudLayout& layout, const MissionHudModel& model, const State& state)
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
				p.Portrait(frame, 0.0f, state, lead.model, lead.object, HudTarget{HudTarget::Kind::Unit, 0});
				DrawGroupMarks(p, frame, model, lead.handle);
				const float left = frame.right + 16.0f * s;
				p.Text(left, area.top, name, 26.0f, p.t.lit);
				const float gap = 24.0f * s;
				const float width = std::min(230.0f * s, model.lead_reserve ? (area.right - left - gap) * 0.5f : area.right - left);
				const DisplayRect health{left, area.top + 40.0f * s, left + width, area.top + 50.0f * s};
				p.Steps(health, lead.max_health > 0.0f ? lead.health / lead.max_health : 0.0f);
				char text[32];
				std::snprintf(text, sizeof(text), "%.0f / %.0f", lead.health, lead.max_health);
				p.Text(left, area.top + 54.0f * s, text, 18.0f, p.t.text);
				if (const std::optional<MissionHudReserve>& reserve = model.lead_reserve)
				{
					const DisplayRect bar{health.right + gap, health.top, health.right + gap + width, health.bottom};
					p.Steps(bar, reserve->amount / reserve->most, ReserveBlue);
					std::snprintf(text, sizeof(text), "%.0f / %.0f", reserve->amount, reserve->most);
					p.Text(bar.left, area.top + 54.0f * s, text, 18.0f, p.t.text);
					p.Text(bar.left, area.top + 82.0f * s, reserve->label, 16.0f, p.t.price);
				}
				if (lead.stance < Stances.size())
					p.Text(left, area.top + 82.0f * s, Stances[lead.stance], 16.0f, p.t.price);
				return;
			}
			p.Text(area.left, area.top, std::to_string(model.units.size()) + " units", 18.0f, p.t.accent);
			for (size_t index = 0; index < layout.units.size() && index < model.units.size(); index++)
			{
				const DisplayRect& tile = layout.units[index];
				const MissionHudUnit& unit = model.units[index];
				const float width = tile.right - tile.left;
				const float height = tile.bottom - tile.top;
				const float health = unit.max_health > 0.0f ? unit.health / unit.max_health : 0.0f;
				if (width > height * 1.2f)
				{
					// The name and the health stand beside the picture.
					const float beside = width - height * 0.8f;
					const float size = std::clamp(height / s / 4.6f, 9.5f, 12.0f);
					const float left = tile.right - beside + 3.0f * s;
					const float middle = (tile.top + tile.bottom) * 0.5f;
					p.Portrait(tile, 0.0f, state, unit.model, 0, HudTarget{HudTarget::Kind::Unit, static_cast<u32>(index)}, true, beside);
					DrawGroupMarks(p, tile, model, unit.handle);
					p.FitText((left + tile.right - 5.0f * s) * 0.5f, middle - (size * 1.2f + 1.0f) * s, MissionHudLayout::UnitName(unit.vtable), size, tile.right - 5.0f * s - left, p.t.text);
					p.Steps({left, middle + 4.0f * s, tile.right - 6.0f * s, middle + 9.0f * s}, health);
					continue;
				}
				const float name_size = std::clamp(width / s / 6.0f, 9.5f, 14.0f);
				const float steps_top = tile.bottom - (width > 60.0f * s ? 9.0f : 7.0f) * s;
				const float strip = tile.bottom - steps_top + (name_size + 4.0f) * s;
				p.Portrait(tile, strip, state, unit.model, 0, HudTarget{HudTarget::Kind::Unit, static_cast<u32>(index)});
				DrawGroupMarks(p, tile, model, unit.handle);
				p.FitText((tile.left + tile.right) * 0.5f, steps_top - (name_size * 1.2f + 1.5f) * s, MissionHudLayout::UnitName(unit.vtable), name_size, width * 0.9f, p.t.text);
				p.Steps({tile.left + 5.0f * s, steps_top, tile.right - 5.0f * s, tile.bottom - 4.0f * s}, health);
			}
		}

		bool CanPay(const MissionHudModel& model, const HudCommand command)
		{
			const bool shifted = command == HudCommand::ShiftedSpecial;
			return (!shifted && command != HudCommand::Special) || MissionHudSpecials::CanPay(model, shifted);
		}

		void DrawOrders(const Painter& p, const MissionHudLayout& layout, const MissionHudModel& model, const State& state)
		{
			for (const DisplayRect& cell : layout.cells)
				p.Box(cell, "box-empty");
			const auto commands = MissionHudLayout::Commands();
			for (u32 index = 0; index < commands.size(); index++)
			{
				const HudCommandInfo& info = commands[index];
				if (!MissionHudLayout::Offers(model, info.command))
					continue;
				const DisplayRect& cell = layout.Cell(info);
				const bool can_pay = CanPay(model, info.command);
				p.Order(cell, HudTarget{HudTarget::Kind::Order, index}, can_pay, state.armed == info.command || IsStanceInForce(model, info.command));
				Icon{p, {(cell.left + cell.right) * 0.5f + 2.0f * p.s, (cell.top + cell.bottom) * 0.5f + 3.0f * p.s}}.Draw(
					info.command);
				p.Text(cell.left + 6.0f * p.s, cell.top + 1.0f * p.s, KeyBindings::ShortLabel(KeyBindings::Process().KeyOf(KeyBindings::For(info.command))), 13.0f, p.t.text);
				if (!can_pay)
					p.draw->AddRectFilled({cell.left, cell.top}, {cell.right, cell.bottom}, StripBack);
			}
		}

		// The units and upgrades on offer, in place of the orders.
		void DrawOffers(const Painter& p, const MissionHudLayout& layout, const MissionHudModel& model, const MissionHudShop& shop,
			const State& state)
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
					p.Box(cell, "box-empty");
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
				const bool upgrade_lit = can_upgrade && p.IsHot({HudTarget::Kind::Upgrade, index});
				const bool can = orders ? shop.CanChoose(model, index) == MissionHudShop::Refusal::None : can_upgrade;
				const ImU32 ink = can ? p.t.text : p.t.dim;
				const bool dimmed = !can && !(item.upgraded && !orders);
				const bool corner = orders && upgrades;
				const HudTarget target{orders ? HudTarget::Kind::Offer : HudTarget::Kind::Upgrade, index};
				const Icon icon{p, {(place.left + place.right) * 0.5f, (place.top + place.bottom) * 0.5f}};
				const float name_width = place.right - place.left - 8.0f * s;
				std::vector<std::string> upgrade_name;
				if (!is_unit)
					upgrade_name = large ? p.Lines(item.good.upgrade_name, name_text, name_width) : std::vector{item.good.upgrade_name};
				if (is_unit)
				{
					p.Portrait(place, (name_room + 1.0f) * s, state, item.Model(), 0, target, !dimmed);
				}
				else
				{
					p.Order(place, target, can);
					const bool two_lines = upgrade_name.size() > 1;
					Icon{p, {icon.middle.x, icon.middle.y - (two_lines ? 5.0f * s : 0.0f)}}.Eye(cell_size / (two_lines ? 6.0f : 5.0f), can ? p.t.lit : p.t.dim);
				}
				// Over a picture the key and the price get a dark ground.
				const auto corner_label = [&](const std::string& text, const float x, const float align, const ImU32 colour) {
					const float width = p.Size(text, corner_text).x;
					const float left = x - width * align;
					if (is_unit)
						p.draw->AddRectFilled({left - 3.0f * s, place.top + 2.5f * s}, {left + width + 3.0f * s, place.top + (corner_text + 4.0f) * s}, StripBack, 3.0f * s);
					p.Text(left, place.top + 2.0f * s, text, corner_text, colour);
				};
				corner_label(std::string(1, MissionHudLayout::CellKey(index)), place.left + 7.0f * s, 0.0f, ink);
				if (orders || upgrades)
					corner_label(std::to_string(orders ? item.cost : item.upgrade_cost), place.right - 6.0f * s, 1.0f, can ? p.t.price : p.t.dim);
				else if (item.upgraded)
					Icon{p, {place.right - 13.0f * s, place.top + 13.0f * s}}.Tick(5.0f, Green);
				const ImU32 name_ink = dimmed ? p.t.dim : p.t.text;
				if (is_unit)
					p.FitText(icon.middle.x, place.bottom - (name_room + 1.0f) * s, item.good.name, name_text, name_width, name_ink);
				for (size_t line = 0; line < upgrade_name.size(); line++)
				{
					const float up = static_cast<float>(upgrade_name.size() - 1 - line) * name_text;
					p.FitText(icon.middle.x, place.bottom - (name_room + 2.0f + up) * s, upgrade_name[line], name_text, name_width, name_ink);
				}
				if (corner)
				{
					const DisplayRect box{badge.left, badge.top, badge.right - 3.0f * s, badge.bottom - name_room * s};
					const Icon arrow{p, {(box.left + box.right) * 0.5f, (box.top + box.bottom) * 0.5f}};
					arrow.Arrow(0.0f, 0.5f, -Pi * 0.5f, cell_size / 8.0f, upgrade_lit ? p.t.lit : can_upgrade ? Green :
																												p.t.dim,
						3.0f);
				}
			}
		}

		// What will be sent, in place of the selection.
		void DrawChosen(const Painter& p, const MissionHudLayout& layout, const MissionHudModel& model, const MissionHudShop& shop,
			const State& state)
		{
			const float s = p.s;
			const DisplayRect& area = layout.selection;
			p.Text(area.left, area.top, MissionHudLayout::Shop(model.faction).title, 18.0f, p.t.accent);
			const auto button = [&](const DisplayRect& place, const HudTarget::Kind kind, const bool enabled, const char* const text, const char* const key) {
				p.Order(place, HudTarget{kind, 0}, enabled);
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
				if (!used)
				{
					p.Box(slot, "box-empty");
					continue;
				}
				constexpr float NameSize = 13.0f;
				const MissionHudShop::Item& item = shop.items[shop.chosen[place]];
				p.Portrait(slot, (NameSize + 5.0f) * s, state, item.Model(), 0, HudTarget{HudTarget::Kind::Chosen, place});
				p.FitText((slot.left + slot.right) * 0.5f, slot.bottom - (NameSize + 4.0f) * s, item.good.name, NameSize, (slot.right - slot.left) * 0.9f, p.t.text);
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
				p.Box(box, used ? "slot" : "box-empty");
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

		void DrawGroups(const Painter& p, const MissionHudLayout& layout, const MissionHudModel& model)
		{
			for (size_t group = 0; group < layout.groups.size(); group++)
			{
				const DisplayRect& tab = layout.groups[group];
				if (tab.right <= tab.left)
					continue;
				const HudTarget target{HudTarget::Kind::Group, static_cast<u32>(group)};
				p.Box(tab, std::string("tab-") + (model.IsSelected(static_cast<u32>(group)) ? "lit" : Look::Of(true, p.IsHot(target), p.IsHeld(target))));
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
				return Hint{own.title, key + (cost == 0 ? "" : "   " + Counted(cost, "credit")), own.hint,
					MissionHudShop::Explain(CanPay(model, info.command) ? MissionHudShop::Refusal::None : MissionHudShop::Refusal::Credits)};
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
			const float bottom = layout.bar.top - std::max(layout.RiseAt(right - width), layout.RiseAt(right)) - 10.0f * s;
			const DisplayRect box{right - width, bottom - text.y - refusal_height - 38.0f * s, right, bottom};
			p.Box(box, "hint");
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

		// Around the origin.
		void DrawCursor(ImDrawList& draw, const GameCursor::Look& look)
		{
			const float s = look.scale;
			const Painter p{&draw, nullptr, MissionHudTheme::Of(look.faction), s, {}, {}};
			if (look.attacks)
			{
				Icon{p, {0.0f, 0.0f}}.Aim(0.0f, 0.0f, 11.0f, p.t.bad);
				return;
			}
			const auto point = [s](const float x, const float y) { return ImVec2(x * s, y * s); };
			const std::array<ImVec2, 4> outline{{point(0.0f, 0.0f), point(17.0f, 16.0f), point(7.5f, 16.5f), point(0.0f, 24.0f)}};
			p.draw->AddConcavePolyFilled(outline.data(), static_cast<int>(outline.size()), p.t.text);
			p.draw->AddPolyline(outline.data(), static_cast<int>(outline.size()), p.t.panel, 1.8f * s, ImDrawFlags_Closed);
			if (look.armed.has_value())
				Icon{p, {30.0f * s, 28.0f * s}}.Draw(*look.armed);
		}
	} // namespace

	void Render(const MissionHudLayout& layout, const MissionHudModel& model, const MissionHudShop& shop, const State& state)
	{
		const HudTarget hot = state.cursor.has_value() ? layout.At(state.cursor->x, state.cursor->y, model) : HudTarget{};
		const Painter p{ImGui::GetBackgroundDrawList(), ImGuiManager::GetStandardFont(), MissionHudTheme::Of(model.faction), layout.scale, hot, state.held};
		if (state.drag.has_value())
			DrawDrag(p, *state.drag, layout);
		DrawFrame(p, layout, shop.open && layout.cells.back().right <= layout.cells.back().left);
		DrawGroups(p, layout, model);
		if (shop.open)
		{
			DrawChosen(p, layout, model, shop, state);
			DrawOffers(p, layout, model, shop, state);
		}
		else
		{
			DrawSelection(p, layout, model, state);
			DrawOrders(p, layout, model, state);
		}
		DrawResources(p, layout, model);
		if (const std::optional<Hint> hint = HintFor(model, shop, hot))
			DrawHint(p, layout, *hint);
		const bool on_world = hot.kind == HudTarget::Kind::None;
		const bool attacks = on_world && !model.units.empty() && (state.armed == HudCommand::Attack || (!state.armed.has_value() && model.on_enemy));
		GameCursor::Process().Show(GameCursor::Look{model.faction, layout.scale, attacks, on_world && !attacks ? state.armed : std::nullopt}, DrawCursor);
	}
} // namespace AVPE::MissionHudView
