// The outlines of the game's flat panels, from its triangles, and the drawings made of them. Fork-local.

#include "AVPE/PanelShape.h"

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <limits>
#include <numbers>
#include <optional>
#include <set>
#include <utility>

namespace AVPE
{
	namespace
	{
		using Point = PanelShape::Point;
		using Loop = PanelShape::Loop;

		// Corners nearer than this are one: the strips meet, but were rounded one by one.
		constexpr float SamePlace = 0.05f;
		// The two edges of a frame's line are no further apart.
		constexpr float WidestLine = 4.5f;
		// Straight parts that turn more than this meet in a corner; less, and they stand for a curve.
		constexpr float SharpestCurve = 41.5f * std::numbers::pi_v<float> / 180.0f;
		// A part this much longer than its neighbour is straight, and the curve starts along it.
		constexpr float StraightShare = 1.8f;
		// Around a drawing, for its lines and their soft edge.
		constexpr float Pad = 3.0f;
		// In the units of the game's flat picture, 448 high.
		constexpr float Line = 0.75f;
		constexpr float ChosenLine = 1.1f;
		constexpr float InnerLine = 0.4f;
		constexpr float LargestMark = 8.0f;

		Point operator-(const Point& a, const Point& b) { return {a.x - b.x, a.y - b.y}; }
		Point operator+(const Point& a, const Point& b) { return {a.x + b.x, a.y + b.y}; }
		Point operator*(const Point& a, const float b) { return {a.x * b, a.y * b}; }
		float Length(const Point& a) { return std::hypot(a.x, a.y); }
		Point Unit(const Point& a) { return a * (1.0f / std::max(Length(a), std::numeric_limits<float>::min())); }

		struct Bounds
		{
			float left = std::numeric_limits<float>::infinity();
			float top = std::numeric_limits<float>::infinity();
			float right = -std::numeric_limits<float>::infinity();
			float bottom = -std::numeric_limits<float>::infinity();

			void Add(const Loop& loop)
			{
				for (const Point& point : loop)
				{
					left = std::min(left, point.x);
					right = std::max(right, point.x);
					top = std::min(top, point.y);
					bottom = std::max(bottom, point.y);
				}
			}
			static Bounds Of(const Loop& loop)
			{
				Bounds bounds;
				bounds.Add(loop);
				return bounds;
			}
			// `inner` is this, one frame's line further in.
			bool Holds(const Bounds& inner) const
			{
				const std::array gaps{inner.left - left, inner.top - top, right - inner.right, bottom - inner.bottom};
				return std::ranges::all_of(gaps, [](const float gap) { return gap >= -SamePlace && gap <= WidestLine; });
			}
		};

		// How an outline passes a point.
		struct Passage
		{
			// The point is a corner.
			bool corner = false;
			bool ends_straight = false;
			bool starts_straight = false;
			// Which way it goes there, when it is none.
			Point way;
		};

		float Turn(const Point& from, const Point& to) { return std::abs(std::atan2(from.x * to.y - from.y * to.x, from.x * to.x + from.y * to.y)); }

		Passage PassageAt(const Loop& loop, const size_t index)
		{
			const Point& here = loop[index];
			const Point in = here - loop[(index + loop.size() - 1) % loop.size()];
			const Point out = loop[(index + 1) % loop.size()] - here;
			const Point from = Unit(in);
			const Point to = Unit(out);
			Passage passage{
				.corner = Turn(from, to) > SharpestCurve,
				.ends_straight = Length(in) > Length(out) * StraightShare,
				.starts_straight = Length(out) > Length(in) * StraightShare,
			};
			passage.way = passage.ends_straight ? from : passage.starts_straight ? to :
			                                                                       Unit(from + to);
			return passage;
		}

		// The point after `from` where the quarter of an ellipse that starts there ends; nothing when none does.
		std::optional<size_t> RoundCornerFrom(const std::vector<Passage>& passages, const size_t from)
		{
			constexpr float Quarter = std::numbers::pi_v<float> * 0.5f;
			constexpr float NearlyQuarter = 0.35f;
			if (!passages[from].ends_straight || passages[from].corner)
				return std::nullopt;
			for (size_t step = 1; step < passages.size(); step++)
			{
				const Passage& passage = passages[(from + step) % passages.size()];
				if (passage.corner || passage.ends_straight)
					return std::nullopt;
				if (passage.starts_straight)
					return std::abs(Turn(passages[from].way, passage.way) - Quarter) < NearlyQuarter ? std::optional(from + step) : std::nullopt;
			}
			return std::nullopt;
		}

		std::string Path(const Loop& corners, const PanelShape::Scale& scale, const Point& origin)
		{
			// Of the way to the corner cut off, for a cubic curve that is nearest to an ellipse.
			constexpr float EllipseReach = 0.5523f;
			Loop loop;
			loop.reserve(corners.size());
			for (const Point& corner : corners)
				loop.push_back({corner.x * scale.x - origin.x, corner.y * scale.y - origin.y});
			const size_t count = loop.size();
			std::vector<Passage> passages;
			passages.reserve(count);
			for (size_t index = 0; index < count; index++)
				passages.push_back(PassageAt(loop, index));
			// The first point may lie in the middle of a round corner.
			const auto straight_end = std::ranges::find_if(passages, [](const Passage& passage) { return passage.corner || passage.ends_straight; });
			const size_t start = straight_end == passages.end() ? 0 : static_cast<size_t>(std::distance(passages.begin(), straight_end));
			std::string path = fmt::format("M{:.2f} {:.2f}", loop[start].x, loop[start].y);
			const auto curve = [&](const Point& first, const Point& last, const Point& to) {
				path += fmt::format("C{:.2f} {:.2f} {:.2f} {:.2f} {:.2f} {:.2f}", first.x, first.y, last.x, last.y, to.x, to.y);
			};
			for (size_t done = 0; done < count;)
			{
				const size_t index = (start + done) % count;
				const Point& from = loop[index];
				if (const std::optional<size_t> end = RoundCornerFrom(passages, index); end.has_value() && done + (*end - index) <= count)
				{
					const Point& to = loop[*end % count];
					const Point& along = passages[index].way;
					const Point& away = passages[*end % count].way;
					const Point across = to - from;
					// Both straight parts, made longer, meet this far on.
					const float cross = along.x * away.y - along.y * away.x;
					const float first = (across.x * away.y - across.y * away.x) / cross;
					const float last = (along.x * across.y - along.y * across.x) / cross;
					if (first > 0.0f && last > 0.0f)
					{
						curve(from + along * (first * EllipseReach), to - away * (last * EllipseReach), to);
						done += *end - index;
						continue;
					}
				}
				const size_t next = (index + 1) % count;
				const Point& to = loop[next];
				const Point straight = to - from;
				const float reach = Length(straight) / 3.0f;
				curve(from + (passages[index].corner ? Unit(straight) : passages[index].way) * reach, to - (passages[next].corner ? Unit(straight) : passages[next].way) * reach, to);
				done++;
			}
			return path + "Z";
		}

		std::string Gradient(const char* const name, const std::string& stops)
		{
			return fmt::format(R"svg(<linearGradient id="{}" x1="0" y1="0" x2="0" y2="1">{}</linearGradient>)svg", name, stops);
		}

		std::string Stop(const float at, const char* const colour, const float opacity)
		{
			return fmt::format(R"svg(<stop offset="{}" stop-color="{}" stop-opacity="{}"/>)svg", at, colour, opacity);
		}
	} // namespace

	PanelShape PanelShape::Of(const std::span<const Vertex> vertices)
	{
		Loop points;
		std::vector<size_t> known;
		known.reserve(vertices.size());
		for (const Vertex& vertex : vertices)
		{
			const auto found = std::ranges::find_if(points, [&](const Point& point) {
				return std::abs(point.x - vertex.place.x) < SamePlace && std::abs(point.y - vertex.place.y) < SamePlace;
			});
			known.push_back(static_cast<size_t>(std::distance(points.begin(), found)));
			if (found == points.end())
				points.push_back(vertex.place);
		}
		// Every triangle's edges, all turning the same way: one that two triangles share is there in both directions.
		std::set<std::pair<size_t, size_t>> edges;
		for (size_t index = 2; index < vertices.size(); index++)
		{
			std::array corners{known[index - 2], known[index - 1], known[index]};
			const Point first = points[corners[1]] - points[corners[0]];
			const Point second = points[corners[2]] - points[corners[0]];
			const float area = first.x * second.y - first.y * second.x;
			if (!vertices[index].ends_triangle || area == 0.0f)
				continue;
			if (area < 0.0f)
				std::swap(corners[1], corners[2]);
			for (size_t corner = 0; corner < corners.size(); corner++)
			{
				const std::pair edge{corners[corner], corners[(corner + 1) % corners.size()]};
				if (edges.erase({edge.second, edge.first}) == 0)
					edges.insert(edge);
			}
		}
		PanelShape shape;
		while (!edges.empty())
		{
			Loop loop;
			const size_t start = edges.begin()->first;
			for (size_t here = start; loop.empty() || here != start;)
			{
				// Where outlines touch, the one that keeps to the same side goes on.
				const Point in = loop.empty() ? Point{} : points[here] - loop.back();
				loop.push_back(points[here]);
				auto best = edges.end();
				float sharpest = -std::numeric_limits<float>::infinity();
				for (auto edge = edges.lower_bound({here, 0}); edge != edges.end() && edge->first == here; ++edge)
				{
					const Point out = points[edge->second] - points[here];
					const float turn = std::atan2(in.x * out.y - in.y * out.x, in.x * out.x + in.y * out.y);
					if (turn > sharpest)
					{
						sharpest = turn;
						best = edge;
					}
				}
				if (best == edges.end())
					break;
				here = best->second;
				edges.erase(best);
			}
			const Bounds bounds = Bounds::Of(loop);
			// Where three strips meet they leave a splinter.
			if (loop.size() >= 3 && bounds.right - bounds.left > 1.0f && bounds.bottom - bounds.top > 1.0f)
				shape.loops.push_back(std::move(loop));
		}
		return shape;
	}

	PanelShape PanelShape::Box(const float width, const float height, const float corner, const float line, const bool tab)
	{
		constexpr int Steps = 6;
		PanelShape shape;
		for (const float inset : {0.0f, line})
		{
			const float right = width - inset;
			const float bottom = height - inset;
			const float near = std::max(corner - inset, 0.5f);
			const float far = tab ? (bottom - inset) * 0.5f : near;
			Loop loop;
			const auto turn = [&](const float x, const float y, const float radius, const float from) {
				for (int step = 0; step <= Steps; step++)
				{
					const float angle = (from + 90.0f * static_cast<float>(step) / Steps) * std::numbers::pi_v<float> / 180.0f;
					const Point point{x + std::cos(angle) * radius, y + std::sin(angle) * radius};
					if (loop.empty() || Length(point - loop.back()) > SamePlace)
						loop.push_back(point);
				}
			};
			turn(inset + near, inset + near, near, 180.0f);
			turn(right - far, inset + far, far, 270.0f);
			turn(right - far, bottom - far, far, 0.0f);
			turn(inset + near, bottom - near, near, 90.0f);
			shape.loops.push_back(std::move(loop));
			if (line <= 0.0f)
				break;
		}
		return shape;
	}

	PanelShape::Point PanelShape::Size() const
	{
		Bounds bounds;
		for (const Loop& loop : loops)
			bounds.Add(loop);
		return loops.empty() ? Point{} : Point{bounds.right - bounds.left, bounds.bottom - bounds.top};
	}

	PanelShape::Drawing PanelShape::Draw(const Part part, const Scale scale) const
	{
		if (loops.empty())
			return {};
		Bounds bounds;
		for (const Loop& loop : loops)
			bounds.Add(loop);
		Drawing drawing{
			.left = static_cast<int>(std::floor(bounds.left * scale.x - Pad)),
			.top = static_cast<int>(std::floor(bounds.top * scale.y - Pad)),
		};
		const Point origin{static_cast<float>(drawing.left), static_cast<float>(drawing.top)};
		const int width = static_cast<int>(std::ceil(bounds.right * scale.x + Pad)) - drawing.left;
		const int height = static_cast<int>(std::ceil(bounds.bottom * scale.y + Pad)) - drawing.top;

		std::string whole;
		for (const Loop& loop : loops)
			whole += Path(loop, scale, origin);
		std::string defs;
		std::string body;
		const auto fill = [&](const std::string& stops) {
			defs = Gradient("g", stops);
			body = fmt::format(R"svg(<path d="{}" fill="url(#g)" fill-rule="evenodd"/>)svg", whole);
		};
		switch (part)
		{
			case Part::Body:
				fill(Stop(0.0f, "#ffffff", 0.94f) + Stop(0.5f, "#8c8c8c", 0.94f) + Stop(1.0f, "#585858", 0.96f));
				break;
			case Part::Sheen:
			case Part::ChosenSheen:
			{
				const bool chosen = part == Part::ChosenSheen;
				fill(Stop(0.0f, "#ffffff", chosen ? 0.24f : 0.14f) + Stop(0.42f, "#ffffff", chosen ? 0.05f : 0.02f) + Stop(0.5f, "#000000", 0.0f) +
					 Stop(1.0f, "#000000", 0.3f));
				if (chosen)
				{
					// A bright mark at the side its label starts on.
					const float tall = bounds.bottom - bounds.top;
					body += fmt::format(R"svg(<path d="M{:.2f} {:.2f}V{:.2f}" fill="none" stroke="#e8ffff" stroke-width="{:.2f}" stroke-linecap="round"/>)svg",
						(bounds.left + 3.1f) * scale.x - origin.x, (bounds.top + tall * 0.28f) * scale.y - origin.y,
						(bounds.bottom - tall * 0.28f) * scale.y - origin.y, 1.2f * scale.y);
				}
				break;
			}
			case Part::Rim:
			case Part::ChosenRim:
			{
				const bool chosen = part == Part::ChosenRim;
				defs = Gradient("g", Stop(0.0f, "#ffffff", 1.0f) + Stop(1.0f, chosen ? "#b0b0b0" : "#808080", 1.0f));
				// A little wider than the game's line: it hides the ground's edge, which is made of straight parts.
				body = fmt::format(R"svg(<path d="{0}" fill="{1}" fill-opacity="0.8" fill-rule="evenodd" stroke="{1}" stroke-opacity="0.8" stroke-width="{2:.2f}"/>)svg", whole,
					chosen ? "#303030" : "#0c0c0c", 1.4f * scale.y);
				const float line = std::max((chosen ? ChosenLine : Line) * scale.y, 1.0f);
				for (const Loop& loop : loops)
				{
					const Bounds own = Bounds::Of(loop);
					// Of a line's two edges the outer one shines.
					const bool inner = std::ranges::any_of(loops, [&](const Loop& other) { return &other != &loop && Bounds::Of(other).Holds(own); });
					// A slider's mark is no line.
					if (!inner && own.right - own.left < LargestMark && own.bottom - own.top < LargestMark && std::ranges::none_of(loops, [&](const Loop& other) { return &other != &loop && own.Holds(Bounds::Of(other)); }))
					{
						body += fmt::format(R"svg(<path d="{0}" fill="#ffffff" stroke="#ffffff" stroke-width="{1:.2f}"/>)svg", Path(loop, scale, origin), scale.y);
						continue;
					}
					body += fmt::format(R"svg(<path d="{}" fill="none" stroke="url(#g)" stroke-width="{:.2f}" stroke-opacity="{}"/>)svg", Path(loop, scale, origin),
						inner ? std::max(InnerLine * scale.y, 1.0f) : line, inner ? (chosen ? 0.5f : 0.28f) : 1.0f);
				}
				break;
			}
		}
		drawing.svg = fmt::format(R"svg(<svg xmlns="http://www.w3.org/2000/svg" width="{0}" height="{1}" viewBox="0 0 {0} {1}"><defs>{2}</defs>{3}</svg>)svg", width, height, defs, body);
		return drawing;
	}
} // namespace AVPE
