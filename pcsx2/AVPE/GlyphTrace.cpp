// The game's letters at the window's resolution, traced from the pictures on the player's disc. Fork-local.

#include "AVPE/GlyphTrace.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace AVPE
{
	namespace
	{
		constexpr float FullAlpha = 128.0f;
		// The outline, in the smoothed coverage: a little inside the half, or thin letters grow fat.
		constexpr float Outline = 0.54f;
		// How much of the coverage is smoothed further, against steps in slanted strokes.
		constexpr float Smoothed = 0.1f;
		// Where the surface is flatter than this for a pixel, the edge stays soft.
		constexpr float FlattestEdge = 0.06f;
		// Ink that covers its texel wholly, whose colour is the letter's.
		constexpr float WholeInk = 0.85f;

		using Weights = std::array<float, 4>;

		// Through the texels.
		Weights Sharp(const float t)
		{
			const float t2 = t * t;
			const float t3 = t2 * t;
			return {-0.5f * t3 + t2 - 0.5f * t, 1.5f * t3 - 2.5f * t2 + 1.0f, -1.5f * t3 + 2.0f * t2 + 0.5f * t, 0.5f * t3 - 0.5f * t2};
		}

		// Between them, without any overshoot.
		Weights Soft(const float t)
		{
			const float t2 = t * t;
			const float t3 = t2 * t;
			return {(1.0f - 3.0f * t + 3.0f * t2 - t3) / 6.0f, (4.0f - 6.0f * t2 + 3.0f * t3) / 6.0f,
				(1.0f + 3.0f * t + 3.0f * t2 - 3.0f * t3) / 6.0f, t3 / 6.0f};
		}

		struct Plane
		{
			int width = 0;
			int height = 0;
			std::vector<float> data;

			Plane(const int plane_width, const int plane_height)
				: width(plane_width)
				, height(plane_height)
				, data(static_cast<size_t>(plane_width) * static_cast<size_t>(plane_height))
			{
			}
			float& At(const int x, const int y) { return data[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)]; }
			float At(const int x, const int y) const { return data[static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)]; }
			// Nothing outside: the next letter of the sheet is no part of this one.
			float Or0(const int x, const int y) const { return x < 0 || y < 0 || x >= width || y >= height ? 0.0f : At(x, y); }
		};

		struct Sample
		{
			int first;
			Weights sharp;
			Weights soft;
		};

		// Where each pixel of one direction looks into the texels.
		std::vector<Sample> Samples(const int count, const float scale, const float phase)
		{
			std::vector<Sample> samples;
			samples.reserve(static_cast<size_t>(count));
			for (int pixel = 0; pixel < count; pixel++)
			{
				const float place = (static_cast<float>(pixel - GlyphTrace::Margin) + 0.5f - phase) / scale - 0.5f;
				const float texel = std::floor(place);
				samples.push_back({static_cast<int>(texel) - 1, Sharp(place - texel), Soft(place - texel)});
			}
			return samples;
		}

		Plane Enlarge(const Plane& from, const std::vector<Sample>& across, const std::vector<Sample>& down, const Weights Sample::* const weights)
		{
			const int width = static_cast<int>(across.size());
			Plane rows(width, from.height);
			for (int y = 0; y < from.height; y++)
			{
				for (int x = 0; x < width; x++)
				{
					const Sample& sample = across[static_cast<size_t>(x)];
					float sum = 0.0f;
					for (int tap = 0; tap < 4; tap++)
						sum += from.Or0(sample.first + tap, y) * (sample.*weights)[static_cast<size_t>(tap)];
					rows.At(x, y) = sum;
				}
			}
			Plane to(width, static_cast<int>(down.size()));
			for (int y = 0; y < to.height; y++)
			{
				const Sample& sample = down[static_cast<size_t>(y)];
				for (int tap = 0; tap < 4; tap++)
				{
					const int row = sample.first + tap;
					if (row < 0 || row >= from.height)
						continue;
					const float weight = (sample.*weights)[static_cast<size_t>(tap)];
					for (int x = 0; x < width; x++)
						to.At(x, y) += rows.At(x, row) * weight;
				}
			}
			return to;
		}

		std::array<float, 4> Colour(const u32 texel)
		{
			return {static_cast<float>(texel & 0xFF) / 255.0f, static_cast<float>((texel >> 8) & 0xFF) / 255.0f,
				static_cast<float>((texel >> 16) & 0xFF) / 255.0f, std::min(static_cast<float>(texel >> 24) / FullAlpha, 1.0f)};
		}

		u32 Pack(const float red, const float green, const float blue, const float alpha)
		{
			const auto byte = [](const float value) { return static_cast<u32>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f)); };
			return byte(red) | (byte(green) << 8) | (byte(blue) << 16) | (byte(alpha) << 24);
		}

		// The ink's colour changes evenly from the letter's top to its foot.
		struct Ink
		{
			std::array<float, 3> top{};
			std::array<float, 3> step{};

			static Ink Of(const std::span<const u32> texels, const Plane& coverage)
			{
				float count = 0.0f;
				float middle = 0.0f;
				std::array<float, 3> mean{};
				const auto each = [&](const auto& take) {
					for (int y = 0; y < coverage.height; y++)
					{
						for (int x = 0; x < coverage.width; x++)
						{
							if (coverage.At(x, y) > WholeInk)
								take(static_cast<float>(y), Colour(texels[static_cast<size_t>(y * coverage.width + x)]));
						}
					}
				};
				each([&](const float y, const std::array<float, 4>& colour) {
					count++;
					middle += y;
					for (size_t part = 0; part < mean.size(); part++)
						mean[part] += colour[part];
				});
				if (count == 0.0f)
					return {.top = {1.0f, 1.0f, 1.0f}};
				middle /= count;
				float spread = 0.0f;
				Ink ink;
				each([&](const float y, const std::array<float, 4>& colour) {
					spread += (y - middle) * (y - middle);
					for (size_t part = 0; part < mean.size(); part++)
						ink.step[part] += (y - middle) * (colour[part] - mean[part] / count);
				});
				for (size_t part = 0; part < mean.size(); part++)
				{
					ink.step[part] = spread == 0.0f ? 0.0f : ink.step[part] / spread;
					ink.top[part] = mean[part] / count - middle * ink.step[part];
				}
				return ink;
			}
		};
	} // namespace

	bool GlyphTrace::HasOneInk(const std::span<const u32> texels)
	{
		constexpr float Coloured = 0.4f;
		constexpr float ColouredShare = 0.05f;
		// A picture has more shades between its lightest and nothing than a letter has at its edges.
		constexpr float MostShades = 1.12f;
		constexpr float FewestWhole = 15.0f;
		float strongest = 0.0f;
		for (const u32 texel : texels)
		{
			const std::array<float, 4> colour = Colour(texel);
			strongest = std::max(strongest, std::max({colour[0], colour[1], colour[2]}) * colour[3]);
		}
		if (strongest == 0.0f)
			return false;
		float seen = 0.0f;
		float coloured = 0.0f;
		float whole = 0.0f;
		float shades = 0.0f;
		for (const u32 texel : texels)
		{
			const std::array<float, 4> colour = Colour(texel);
			const auto [least, most] = std::minmax({colour[0], colour[1], colour[2]});
			const float covered = most * colour[3] / strongest;
			whole += covered > WholeInk ? 1.0f : 0.0f;
			shades += covered > 0.25f && covered < 0.75f ? 1.0f : 0.0f;
			if (colour[3] < 0.5f)
				continue;
			seen++;
			coloured += most - least > Coloured ? 1.0f : 0.0f;
		}
		return coloured <= seen * ColouredShare && (whole < FewestWhole || shades <= whole * MostShades);
	}

	GlyphTrace::Picture GlyphTrace::Draw(const std::span<const u32> texels, const int width, const int height, const float scale_x, const float scale_y, const float phase)
	{
		if (width <= 0 || height <= 0 || scale_x <= 0.0f || scale_y <= 0.0f || texels.size() < static_cast<size_t>(width) * static_cast<size_t>(height))
			return {};
		const std::vector<Sample> across = Samples(static_cast<int>(std::ceil(static_cast<float>(width) * scale_x)) + 2 * Margin + 1, scale_x, phase);
		const std::vector<Sample> down = Samples(static_cast<int>(std::ceil(static_cast<float>(height) * scale_y)) + 2 * Margin, scale_y, 0.0f);
		Picture picture{.width = static_cast<int>(across.size()), .height = static_cast<int>(down.size())};
		picture.data.resize(across.size() * down.size());
		std::array<Plane, 4> parts{Plane(width, height), Plane(width, height), Plane(width, height), Plane(width, height)};
		Plane coverage(width, height);
		float strongest = 0.0f;
		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < width; x++)
			{
				const std::array<float, 4> colour = Colour(texels[static_cast<size_t>(y * width + x)]);
				for (size_t part = 0; part < 3; part++)
					parts[part].At(x, y) = colour[part] * colour[3];
				parts[3].At(x, y) = colour[3];
				coverage.At(x, y) = std::max({colour[0], colour[1], colour[2]}) * colour[3];
				strongest = std::max(strongest, coverage.At(x, y));
			}
		}
		if (!HasOneInk(texels))
		{
			const std::array<Plane, 4> large{Enlarge(parts[0], across, down, &Sample::sharp), Enlarge(parts[1], across, down, &Sample::sharp),
				Enlarge(parts[2], across, down, &Sample::sharp), Enlarge(parts[3], across, down, &Sample::sharp)};
			for (size_t pixel = 0; pixel < picture.data.size(); pixel++)
			{
				const float alpha = std::clamp(large[3].data[pixel], 0.0f, 1.0f);
				if (alpha > 0.0f)
					picture.data[pixel] = Pack(large[0].data[pixel] / alpha, large[1].data[pixel] / alpha, large[2].data[pixel] / alpha, alpha);
			}
			return picture;
		}

		for (float& value : coverage.data)
			value /= strongest;
		Plane shadow(width, height);
		for (size_t texel = 0; texel < shadow.data.size(); texel++)
		{
			const float ink = coverage.data[texel];
			shadow.data[texel] = ink > 0.75f ? 0.0f : std::clamp((parts[3].data[texel] - ink) / (1.0f - ink), 0.0f, 1.0f);
		}
		// The shadow goes on under the ink's edge.
		Plane under = shadow;
		for (int y = 0; y < height; y++)
		{
			for (int x = 0; x < width; x++)
			{
				if (coverage.At(x, y) <= 0.5f)
					continue;
				for (int near = 0; near < 9; near++)
					under.At(x, y) = std::max(under.At(x, y), shadow.Or0(x + near % 3 - 1, y + near / 3 - 1));
			}
		}

		const Ink ink = Ink::Of(texels, coverage);
		const Plane sharp = Enlarge(coverage, across, down, &Sample::sharp);
		const Plane soft = Enlarge(coverage, across, down, &Sample::soft);
		const Plane dark = Enlarge(under, across, down, &Sample::soft);
		Plane surface(picture.width, picture.height);
		for (size_t pixel = 0; pixel < surface.data.size(); pixel++)
			surface.data[pixel] = sharp.data[pixel] * (1.0f - Smoothed) + soft.data[pixel] * Smoothed;
		for (int y = 0; y < picture.height; y++)
		{
			const float row = (static_cast<float>(y - Margin) + 0.5f) / scale_y - 0.5f;
			std::array<float, 3> colour{};
			for (size_t part = 0; part < colour.size(); part++)
				colour[part] = std::clamp(ink.top[part] + ink.step[part] * std::clamp(row, 0.0f, static_cast<float>(height - 1)), 0.0f, 1.0f);
			for (int x = 0; x < picture.width; x++)
			{
				const float slope_x = (surface.Or0(x + 1, y) - surface.Or0(x - 1, y)) * 0.5f;
				const float slope_y = (surface.Or0(x, y + 1) - surface.Or0(x, y - 1)) * 0.5f;
				const float slope = std::max(std::hypot(slope_x, slope_y), FlattestEdge);
				const float covered = std::clamp((surface.At(x, y) - Outline) / slope + 0.5f, 0.0f, 1.0f);
				const float alpha = covered + (1.0f - covered) * std::clamp(dark.At(x, y), 0.0f, 1.0f);
				if (alpha > 0.0f)
				{
					const float share = covered / alpha;
					picture.data[static_cast<size_t>(y * picture.width + x)] = Pack(colour[0] * share, colour[1] * share, colour[2] * share, alpha);
				}
			}
		}
		return picture;
	}
} // namespace AVPE
