// Makes a finer texture from one of the game's own. Fork-local.

#include "AVPE/TextureMaker.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <utility>

namespace AVPE
{
	namespace
	{
		// What the network sees beyond each side, so that a tile has no seam.
		constexpr s32 Margin = 16;
		// How much of the texture's own finest grain, which the network takes for noise, comes back.
		constexpr float Grain = 0.5f;
		constexpr s32 SoftRadius = 8;
		constexpr float SoftWidth = 1.5f;
		// The scale of what counts as a line or an edge, in the game's texels.
		constexpr float LineWidth = 1.0f;
		constexpr float LineLength = 3.0f;
		constexpr u8 Clear = 8;
		constexpr u32 SpreadSteps = 32;
		constexpr float LinesFrom = 0.5f;
		constexpr float LinesTo = 0.85f;
		constexpr float StrongFrom = 2.0f;
		constexpr float StrongTo = 4.0f;
		// How rough the smoothest tenth is against the whole: 0.68 and more for the game's ground and rock, 0.61 and less for
		// gear, skin and buildings.
		constexpr float GroundFrom = 0.61f;
		constexpr float GroundTo = 0.68f;
		// The specks of the finer sizes, against those of the game's.
		constexpr float Specks = 0.9f;
		// How far a finer pixel may leave the range of the game's texels beside it, else thin lines shine.
		constexpr float Overshoot = 0.15f;

		using Plane = std::vector<float>;

		s32 Wrap(const s32 place, const s32 size, const bool repeats)
		{
			return repeats ? ((place % size) + size) % size : std::clamp(place, 0, size - 1);
		}

		struct Frame
		{
			s32 width;
			s32 height;
			bool across;
			bool down;

			size_t At(const s32 x, const s32 y) const { return static_cast<size_t>(Wrap(y, height, down)) * width + Wrap(x, width, across); }
		};

		// What cannot be seen gets the colour beside it, else its own shows at the edges of leaves.
		void SpreadColours(std::vector<TextureMaker::Colour>* const pixels, const Frame& frame)
		{
			std::vector<u8> known(pixels->size());
			for (size_t at = 0; at < pixels->size(); at++)
				known[at] = (*pixels)[at][3] >= Clear;
			if (std::ranges::none_of(known, [](const u8 seen) { return seen != 0; }))
				return;
			for (u32 step = 0; step < SpreadSteps && std::ranges::any_of(known, [](const u8 seen) { return seen == 0; }); step++)
			{
				std::vector<u8> next = known;
				for (s32 y = 0; y < frame.height; y++)
				{
					for (s32 x = 0; x < frame.width; x++)
					{
						const size_t at = frame.At(x, y);
						if (known[at] != 0)
							continue;
						std::array<u32, 3> sum{};
						u32 count = 0;
						for (s32 dy = -1; dy <= 1; dy++)
						{
							for (s32 dx = -1; dx <= 1; dx++)
							{
								const size_t beside = frame.At(x + dx, y + dy);
								if (known[beside] == 0)
									continue;
								count++;
								for (u32 colour = 0; colour < 3; colour++)
									sum[colour] += (*pixels)[beside][colour];
							}
						}
						if (count == 0)
							continue;
						for (u32 colour = 0; colour < 3; colour++)
							(*pixels)[at][colour] = static_cast<u8>(sum[colour] / count);
						next[at] = 1;
					}
				}
				known = std::move(next);
			}
		}

		std::array<float, 4> CubicWeights(const float t)
		{
			const float t2 = t * t;
			const float t3 = t2 * t;
			return {0.5f * (-t3 + 2.0f * t2 - t), 0.5f * (3.0f * t3 - 5.0f * t2 + 2.0f), 0.5f * (-3.0f * t3 + 4.0f * t2 + t), 0.5f * (t3 - t2)};
		}

		Plane EnlargeSmoothly(const Plane& plane, const Frame& frame)
		{
			constexpr s32 Times = TextureMaker::Times;
			std::array<std::array<float, 4>, Times> weights;
			std::array<s32, Times> first;
			for (s32 part = 0; part < Times; part++)
			{
				const float place = (static_cast<float>(part) + 0.5f) / Times - 0.5f;
				const float whole = std::floor(place);
				first[part] = static_cast<s32>(whole) - 1;
				weights[part] = CubicWeights(place - whole);
			}
			const s32 width = frame.width * Times;
			Plane across(static_cast<size_t>(width) * frame.height);
			for (s32 y = 0; y < frame.height; y++)
			{
				for (s32 x = 0; x < width; x++)
				{
					float sum = 0.0f;
					for (s32 tap = 0; tap < 4; tap++)
						sum += weights[x % Times][tap] * plane[frame.At(x / Times + first[x % Times] + tap, y)];
					across[static_cast<size_t>(y) * width + x] = sum;
				}
			}
			Plane made(across.size() * Times);
			for (s32 y = 0; y < frame.height * Times; y++)
			{
				for (s32 tap = 0; tap < 4; tap++)
				{
					const float weight = weights[y % Times][tap];
					const float* const from = across.data() + static_cast<size_t>(Wrap(y / Times + first[y % Times] + tap, frame.height, frame.down)) * width;
					float* const to = made.data() + static_cast<size_t>(y) * width;
					for (s32 x = 0; x < width; x++)
						to[x] += weight * from[x];
				}
			}
			return made;
		}

		Plane Soften(const Plane& plane, const Frame& frame, const float width = SoftWidth)
		{
			std::array<float, SoftRadius * 2 + 1> weights;
			float sum = 0.0f;
			for (s32 tap = -SoftRadius; tap <= SoftRadius; tap++)
				sum += weights[tap + SoftRadius] = std::exp(-static_cast<float>(tap * tap) / (2.0f * width * width));
			Plane across(plane.size());
			Plane made(plane.size());
			for (s32 y = 0; y < frame.height; y++)
				for (s32 x = 0; x < frame.width; x++)
					for (s32 tap = -SoftRadius; tap <= SoftRadius; tap++)
						across[frame.At(x, y)] += weights[tap + SoftRadius] / sum * plane[frame.At(x + tap, y)];
			for (s32 y = 0; y < frame.height; y++)
				for (s32 x = 0; x < frame.width; x++)
					for (s32 tap = -SoftRadius; tap <= SoftRadius; tap++)
						made[frame.At(x, y)] += weights[tap + SoftRadius] / sum * across[frame.At(x, y + tap)];
			return made;
		}

		// The least and the most of the nine texels around each.
		std::pair<Plane, Plane> RangeBeside(const Plane& plane, const Frame& frame)
		{
			std::pair<Plane, Plane> range{Plane(plane.size()), Plane(plane.size())};
			for (s32 y = 0; y < frame.height; y++)
			{
				for (s32 x = 0; x < frame.width; x++)
				{
					float least = plane[frame.At(x, y)];
					float most = least;
					for (s32 beside = 0; beside < 9; beside++)
					{
						const float value = plane[frame.At(x + beside % 3 - 1, y + beside / 3 - 1)];
						least = std::min(least, value);
						most = std::max(most, value);
					}
					const float more = (most - least) * Overshoot;
					range.first[frame.At(x, y)] = least - more;
					range.second[frame.At(x, y)] = most + more;
				}
			}
			return range;
		}

		float Ramp(const float value, const float from, const float to)
		{
			const float share = std::clamp((value - from) / (to - from), 0.0f, 1.0f);
			return share * share * (3.0f - 2.0f * share);
		}

		Plane Brightness(const std::vector<TextureMaker::Colour>& pixels)
		{
			Plane made(pixels.size());
			std::ranges::transform(pixels, made.begin(), [](const TextureMaker::Colour& pixel) { return 0.3f * pixel[0] + 0.59f * pixel[1] + 0.11f * pixel[2]; });
			return made;
		}

		// Where the texture shows lines and edges, 1, and where only specks, 0. Of specks the network makes brush strokes.
		Plane FindLines(const Plane& brightness, const Frame& frame)
		{
			const Plane soft = Soften(brightness, frame, LineWidth);
			Plane across(soft.size());
			Plane down(soft.size());
			Plane both(soft.size());
			for (s32 y = 0; y < frame.height; y++)
			{
				for (s32 x = 0; x < frame.width; x++)
				{
					const float dx = soft[frame.At(x + 1, y)] - soft[frame.At(x - 1, y)];
					const float dy = soft[frame.At(x, y + 1)] - soft[frame.At(x, y - 1)];
					const size_t at = frame.At(x, y);
					across[at] = dx * dx;
					down[at] = dy * dy;
					both[at] = dx * dy;
				}
			}
			across = Soften(across, frame, LineLength);
			down = Soften(down, frame, LineLength);
			both = Soften(both, frame, LineLength);
			float mean = 0.0f;
			for (size_t at = 0; at < soft.size(); at++)
				mean += (across[at] + down[at]) / static_cast<float>(soft.size());
			Plane lines(soft.size());
			for (size_t at = 0; at < soft.size(); at++)
			{
				const float strength = across[at] + down[at];
				const float apart = across[at] - down[at];
				const float one_way = std::sqrt(apart * apart + 4.0f * both[at] * both[at]) / (strength + 0.01f);
				lines[at] = std::max(Ramp(one_way, LinesFrom, LinesTo), Ramp(strength / (mean + 0.01f), StrongFrom, StrongTo));
			}
			return Soften(lines, frame);
		}

		// 1 for ground and rock, which are rough all over; 0 for made things.
		float GroundShare(const Plane& rough)
		{
			Plane sorted = rough;
			const auto tenth = sorted.begin() + static_cast<ptrdiff_t>(sorted.size() / 10);
			std::ranges::nth_element(sorted, tenth);
			const float mean = std::accumulate(rough.begin(), rough.end(), 0.0f) / static_cast<float>(rough.size());
			return mean > 0.0f ? Ramp(*tenth / mean, GroundFrom, GroundTo) : 0.0f;
		}

		// From -1 to 1, the same for the same place.
		float Speck(const u32 x, const u32 y)
		{
			u32 value = x * 0x9E3779B1u ^ y * 0x85EBCA77u;
			value = (value ^ (value >> 15)) * 0xC2B2AE3Du;
			value = (value ^ (value >> 13)) * 0x27D4EB2Fu;
			return static_cast<float>(value ^ (value >> 16)) / 2147483648.0f - 1.0f;
		}

		u8 ToByte(const float value)
		{
			return static_cast<u8>(std::clamp(value, 0.0f, 255.0f) + 0.5f);
		}

		// Half the size; what is clear does not colour what is not.
		std::vector<TextureMaker::Colour> Halve(const std::vector<TextureMaker::Colour>& pixels, const u32 width, const u32 height)
		{
			std::vector<TextureMaker::Colour> made(pixels.size() / 4);
			for (u32 y = 0; y < height / 2; y++)
			{
				for (u32 x = 0; x < width / 2; x++)
				{
					std::array<u32, 3> sum{};
					u32 alpha = 0;
					u32 weight = 0;
					for (u32 part = 0; part < 4; part++)
					{
						const TextureMaker::Colour& pixel = pixels[static_cast<size_t>(y * 2 + part / 2) * width + x * 2 + part % 2];
						const u32 share = pixel[3] + 1u;
						for (u32 colour = 0; colour < 3; colour++)
							sum[colour] += pixel[colour] * share;
						weight += share;
						alpha += pixel[3];
					}
					TextureMaker::Colour& pixel = made[static_cast<size_t>(y) * (width / 2) + x];
					for (u32 colour = 0; colour < 3; colour++)
						pixel[colour] = static_cast<u8>((sum[colour] + weight / 2) / weight);
					pixel[3] = static_cast<u8>((alpha + 2) / 4);
				}
			}
			return made;
		}

		using AlphaCounts = std::array<size_t, 256>;

		AlphaCounts CountAlpha(const std::vector<TextureMaker::Colour>& pixels)
		{
			AlphaCounts counts{};
			for (const TextureMaker::Colour& pixel : pixels)
				counts[pixel[3]]++;
			return counts;
		}

		float ShareAbove(const AlphaCounts& counts, const size_t pixels, const float alpha)
		{
			size_t above = 0;
			for (u32 value = 0; value < counts.size(); value++)
				above += static_cast<float>(value) > alpha ? counts[value] : 0;
			return static_cast<float>(above) / static_cast<float>(pixels);
		}

		// Leaves keep the area they cover in every level, else they thin out from far away.
		void KeepCover(std::vector<TextureMaker::Colour>* const pixels, const float cover)
		{
			const AlphaCounts counts = CountAlpha(*pixels);
			u32 limit = 1;
			while (limit < TextureMaker::LeafAlpha * 2u && ShareAbove(counts, pixels->size(), static_cast<float>(limit)) > cover)
				limit++;
			const float times = static_cast<float>(TextureMaker::LeafAlpha) / static_cast<float>(limit);
			for (TextureMaker::Colour& pixel : *pixels)
				pixel[3] = static_cast<u8>(std::min(std::lround(static_cast<float>(pixel[3]) * times), 128L));
		}

		// Most of it is either solid or clear.
		bool IsCutOut(const AlphaCounts& counts, const size_t pixels)
		{
			size_t clear = 0;
			size_t solid = 0;
			for (u32 value = 0; value < counts.size(); value++)
			{
				clear += value < TextureMaker::LeafAlpha / 4 ? counts[value] : 0;
				solid += value >= 128 - TextureMaker::LeafAlpha / 4 ? counts[value] : 0;
			}
			return clear > pixels / 100 && solid > pixels / 100 && clear + solid > pixels * 3 / 4;
		}
	} // namespace

	bool TextureMaker::IsWorthIt(const u32 width, const u32 height)
	{
		const auto fits = [](const u32 side) { return side >= SmallestSide && side <= LargestSide && side % SmallestSide == 0; };
		return fits(width) && fits(height);
	}

	size_t TextureMaker::SizeOf(const u32 width, const u32 height)
	{
		size_t size = 0;
		for (u32 level = 0; level < Levels; level++)
			size += BlockCompression::PictureBytes(width * Times >> level, height * Times >> level);
		return size;
	}

	std::optional<std::vector<TextureMaker::Colour>> TextureMaker::Enlarge(const Texture& texture, const std::function<bool()>& stop) const
	{
		const Frame frame{static_cast<s32>(texture.width), static_cast<s32>(texture.height), texture.use.repeats_across, texture.use.repeats_down};
		std::vector<Colour> pixels = texture.pixels;
		// Ground is drawn whole, whatever alpha its texture holds, so only leaves lose what is under their clear parts.
		if (texture.use.cut_out)
			SpreadColours(&pixels, frame);
		const size_t wide = static_cast<size_t>(texture.width) * Times;
		std::vector<Colour> made(wide * texture.height * Times, pixels[0]);

		const bool one_colour = std::ranges::all_of(pixels, [&pixels](const Colour& pixel) { return std::equal(pixel.begin(), pixel.begin() + 3, pixels[0].begin()); });
		if (!one_colour)
		{
			PictureNetwork::Picture picture{.width = texture.width + Margin * 2, .height = texture.height + Margin * 2, .colours = {}};
			picture.colours.reserve(static_cast<size_t>(picture.width) * picture.height * 3);
			for (s32 y = -Margin; y < frame.height + Margin; y++)
				for (s32 x = -Margin; x < frame.width + Margin; x++)
					for (u32 colour = 0; colour < 3; colour++)
						picture.colours.push_back(static_cast<float>(pixels[frame.At(x, y)][colour]) / 255.0f);
			const std::optional<PictureNetwork::Picture> fine = m_network.Enlarge(picture, stop);
			if (!fine)
				return std::nullopt;
			const auto fine_at = [&fine](const size_t x, const size_t y, const u32 colour) {
				return fine->colours[((y + Margin * Times) * fine->width + x + Margin * Times) * 3 + colour] * 255.0f;
			};
			const Plane brightness = Brightness(pixels);
			Plane rough = Soften(brightness, frame, LineWidth);
			for (size_t at = 0; at < rough.size(); at++)
				rough[at] = (brightness[at] - rough[at]) * (brightness[at] - rough[at]);
			rough = Soften(rough, frame, LineLength);
			std::ranges::transform(rough, rough.begin(), [](const float square) { return std::sqrt(square); });
			const float ground = GroundShare(rough);
			rough = EnlargeSmoothly(rough, frame);
			const Plane lines = EnlargeSmoothly(FindLines(brightness, frame), frame);
			// Specks half and a quarter the size of the game's, as natural ground goes on.
			const Frame half{frame.width * 2, frame.height * 2, frame.across, frame.down};
			const Frame full{static_cast<s32>(wide), frame.height * static_cast<s32>(Times), frame.across, frame.down};
			const Plane own_brightness = EnlargeSmoothly(brightness, frame);
			Plane specks(made.size());
			for (s32 y = 0; y < full.height; y++)
			{
				for (s32 x = 0; x < full.width; x++)
				{
					const auto between = [&half, x, y](const s32 dx, const s32 dy) {
						const s32 left = (x + dx) / 2 + (x + dx) % 2;
						const s32 top = (y + dy) / 2 + (y + dy) % 2;
						return Speck(static_cast<u32>(half.At(left, top)), 1);
					};
					const float middle = (between(0, 0) + between(-1, 0) + between(0, -1) + between(-1, -1)) * 0.25f;
					specks[full.At(x, y)] = middle * 1.4f + Speck(static_cast<u32>(x), static_cast<u32>(y) + 7919u) * 0.45f;
				}
			}
			for (u32 colour = 0; colour < 3; colour++)
			{
				Plane own(pixels.size());
				std::ranges::transform(pixels, own.begin(), [colour](const Colour& pixel) { return static_cast<float>(pixel[colour]); });
				auto [least, most] = RangeBeside(own, frame);
				least = EnlargeSmoothly(least, frame);
				most = EnlargeSmoothly(most, frame);
				own = EnlargeSmoothly(own, frame);
				// What the network changed, seen in the size of the game's texture.
				Plane lost(pixels.size());
				for (size_t y = 0; y < texture.height; y++)
				{
					for (size_t x = 0; x < texture.width; x++)
					{
						float sum = 0.0f;
						for (size_t part = 0; part < static_cast<size_t>(Times) * Times; part++)
							sum += fine_at(x * Times + part % Times, y * Times + part / Times, colour);
						lost[y * texture.width + x] = static_cast<float>(pixels[y * texture.width + x][colour]) - sum / (Times * Times);
					}
				}
				const Plane soft = Soften(lost, frame);
				for (size_t at = 0; at < lost.size(); at++)
					lost[at] = soft[at] + (lost[at] - soft[at]) * Grain;
				const Plane back = EnlargeSmoothly(lost, frame);
				for (size_t y = 0; y < static_cast<size_t>(texture.height) * Times; y++)
					for (size_t x = 0; x < wide; x++)
					{
						const size_t at = y * wide + x;
						const float drawn = std::clamp(fine_at(x, y, colour) + back[at], std::min(least[at], most[at]), std::max(least[at], most[at]));
						// In the texture's own hue.
						const float speck = specks[at] * rough[at] * Specks * own[at] / std::max(own_brightness[at], 1.0f);
						made[at][colour] = ToByte(std::lerp(own[at] + speck, drawn, std::clamp(lines[at] + 1.0f - ground, 0.0f, 1.0f)));
					}
			}
		}

		const bool one_alpha = std::ranges::all_of(texture.pixels, [&texture](const Colour& pixel) { return pixel[3] == texture.pixels[0][3]; });
		if (!one_alpha)
		{
			Plane alpha(texture.pixels.size());
			std::ranges::transform(texture.pixels, alpha.begin(), [](const Colour& pixel) { return static_cast<float>(pixel[3]); });
			const Plane fine = EnlargeSmoothly(alpha, frame);
			const float most = *std::ranges::max_element(alpha);
			for (size_t at = 0; at < made.size(); at++)
				made[at][3] = ToByte(std::min(fine[at], most));
		}
		return made;
	}

	std::optional<TextureMaker::Made> TextureMaker::Make(const Texture& texture, const std::function<bool()>& stop) const
	{
		std::optional<std::vector<Colour>> pixels = Enlarge(texture, stop);
		if (!pixels)
			return std::nullopt;
		Made made{.width = texture.width * Times, .height = texture.height * Times, .alpha = {}, .blocks = {}};
		const auto [least, most] = std::ranges::minmax_element(*pixels, {}, [](const Colour& pixel) { return pixel[3]; });
		// Packed, a soft alpha may come out one higher.
		made.alpha = {(*least)[3], (*least)[3] == (*most)[3] ? (*most)[3] : static_cast<u8>(std::min((*most)[3] + 1, 255))};
		const AlphaCounts counts = CountAlpha(*pixels);
		const bool cut_out = texture.use.cut_out && IsCutOut(counts, pixels->size());
		const float cover = ShareAbove(counts, pixels->size(), LeafAlpha);
		made.blocks.reserve(SizeOf(texture.width, texture.height));
		std::vector<Colour> level = std::move(*pixels);
		for (u32 index = 0; index < Levels; index++)
		{
			if (stop())
				return std::nullopt;
			const u32 width = made.width >> index;
			const u32 height = made.height >> index;
			if (cut_out && index != 0)
			{
				std::vector<Colour> covering = level;
				KeepCover(&covering, cover);
				BlockCompression::Pack(covering, width, height, &made.blocks);
			}
			else
			{
				BlockCompression::Pack(level, width, height, &made.blocks);
			}
			if (index + 1 < Levels)
				level = Halve(level, width, height);
		}
		return made;
	}
} // namespace AVPE
