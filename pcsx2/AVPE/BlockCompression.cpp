// Packs pictures into BC7 blocks, which every desktop graphics card reads as they are. Fork-local.

#include "AVPE/BlockCompression.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace AVPE::BlockCompression
{
	namespace
	{
		// Of BC7's eight ways only the sixth: two ends of a line in colour and alpha, 7 bits and a shared lowest one each, and
		// a 4 bit place between them for each pixel.
		constexpr u32 Pixels = BlockPixels * BlockPixels;
		constexpr u32 Places = 16;
		constexpr u32 ModeBit = 6;
		constexpr std::array<u32, Places> Weights{0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};

		using Point = std::array<float, 4>;

		struct End
		{
			std::array<u32, 4> high{};
			u32 low = 0;

			u32 Value(const u32 channel) const { return high[channel] << 1 | low; }
		};

		class BitWriter final
		{
		public:
			void Put(const u64 value, const u32 bits)
			{
				for (u32 bit = 0; bit < bits; bit++, m_place++)
					m_block[m_place / 8] |= static_cast<u8>((value >> bit & 1) << (m_place % 8));
			}
			const std::array<u8, BlockBytes>& Block() const { return m_block; }

		private:
			std::array<u8, BlockBytes> m_block{};
			u32 m_place = 0;
		};

		class BitReader final
		{
		public:
			explicit BitReader(const std::array<u8, BlockBytes>& block)
				: m_block(block)
			{
			}
			u32 Take(const u32 bits)
			{
				u32 value = 0;
				for (u32 bit = 0; bit < bits; bit++, m_place++)
					value |= static_cast<u32>(m_block[m_place / 8] >> (m_place % 8) & 1) << bit;
				return value;
			}

		private:
			const std::array<u8, BlockBytes>& m_block;
			u32 m_place = 0;
		};

		End Quantize(const Point& point, const bool even_only)
		{
			End best;
			float least = 1e30f;
			for (u32 low = 0; low < (even_only ? 1u : 2u); low++)
			{
				End end{.high = {}, .low = low};
				float error = 0.0f;
				for (u32 channel = 0; channel < 4; channel++)
				{
					end.high[channel] = static_cast<u32>(std::clamp(std::lround((point[channel] - static_cast<float>(low)) * 0.5f), 0L, 127L));
					const float off = static_cast<float>(end.Value(channel)) - point[channel];
					error += off * off;
				}
				if (error < least)
				{
					least = error;
					best = end;
				}
			}
			return best;
		}

		u32 Between(const u32 from, const u32 to, const u32 place)
		{
			return (from * (64 - Weights[place]) + to * Weights[place] + 32) >> 6;
		}

		struct Fit
		{
			End from;
			End to;
			std::array<u32, Pixels> places{};
			float error = 1e30f;
		};

		Fit Place(const std::array<Point, Pixels>& points, const Point& from, const Point& to, const bool even_only)
		{
			Fit fit{.from = Quantize(from, even_only), .to = Quantize(to, even_only), .places = {}, .error = 0.0f};
			std::array<Point, Places> line;
			for (u32 place = 0; place < Places; place++)
				for (u32 channel = 0; channel < 4; channel++)
					line[place][channel] = static_cast<float>(Between(fit.from.Value(channel), fit.to.Value(channel), place));
			Point along;
			float length = 0.0f;
			for (u32 channel = 0; channel < 4; channel++)
			{
				along[channel] = line[Places - 1][channel] - line[0][channel];
				length += along[channel] * along[channel];
			}
			const auto error_at = [&line](const Point& point, const u32 place) {
				float error = 0.0f;
				for (u32 channel = 0; channel < 4; channel++)
				{
					const float off = line[place][channel] - point[channel];
					error += off * off;
				}
				return error;
			};
			for (u32 pixel = 0; pixel < Pixels; pixel++)
			{
				float part = 0.0f;
				for (u32 channel = 0; channel < 4; channel++)
					part += (points[pixel][channel] - line[0][channel]) * along[channel];
				const s32 guess = length > 0.0f ? static_cast<s32>(std::lround(std::clamp(part / length, 0.0f, 1.0f) * (Places - 1))) : 0;
				float least = 1e30f;
				for (s32 place = std::max(guess - 1, 0); place <= std::min<s32>(guess + 1, Places - 1); place++)
				{
					const float error = error_at(points[pixel], static_cast<u32>(place));
					if (error < least)
					{
						least = error;
						fit.places[pixel] = static_cast<u32>(place);
					}
				}
				fit.error += least;
			}
			return fit;
		}

		// The ends that suit the places best.
		std::optional<std::array<Point, 2>> Refine(const std::array<Point, Pixels>& points, const std::array<u32, Pixels>& places)
		{
			float aa = 0.0f;
			float ab = 0.0f;
			float bb = 0.0f;
			Point a{};
			Point b{};
			for (u32 pixel = 0; pixel < Pixels; pixel++)
			{
				const float to = static_cast<float>(Weights[places[pixel]]) / 64.0f;
				const float from = 1.0f - to;
				aa += from * from;
				ab += from * to;
				bb += to * to;
				for (u32 channel = 0; channel < 4; channel++)
				{
					a[channel] += from * points[pixel][channel];
					b[channel] += to * points[pixel][channel];
				}
			}
			const float determinant = aa * bb - ab * ab;
			if (std::abs(determinant) < 1e-4f)
				return std::nullopt;
			std::array<Point, 2> ends;
			for (u32 channel = 0; channel < 4; channel++)
			{
				ends[0][channel] = std::clamp((a[channel] * bb - b[channel] * ab) / determinant, 0.0f, 255.0f);
				ends[1][channel] = std::clamp((b[channel] * aa - a[channel] * ab) / determinant, 0.0f, 255.0f);
			}
			return ends;
		}
	} // namespace

	std::array<u8, BlockBytes> PackBlock(const std::array<Colour, Pixels>& pixels)
	{
		std::array<Point, Pixels> points;
		Point middle{};
		bool even_only = true;
		for (u32 pixel = 0; pixel < Pixels; pixel++)
		{
			for (u32 channel = 0; channel < 4; channel++)
			{
				points[pixel][channel] = pixels[pixel][channel];
				middle[channel] += points[pixel][channel] / Pixels;
			}
			// The lowest bit is the colour's and the alpha's: one alpha for all of the block must come out as it is.
			even_only &= pixels[pixel][3] == pixels[0][3] && pixels[pixel][3] % 2 == 0;
		}
		// The line through the middle along which the pixels differ most.
		std::array<Point, 4> spread{};
		for (const Point& point : points)
			for (u32 row = 0; row < 4; row++)
				for (u32 column = 0; column < 4; column++)
					spread[row][column] += (point[row] - middle[row]) * (point[column] - middle[column]);
		Point axis{1.0f, 1.0f, 1.0f, even_only ? 0.0f : 1.0f};
		for (u32 turn = 0; turn < 6; turn++)
		{
			Point next{};
			float most = 0.0f;
			for (u32 row = 0; row < 4; row++)
			{
				for (u32 column = 0; column < 4; column++)
					next[row] += spread[row][column] * axis[column];
				most = std::max(most, std::abs(next[row]));
			}
			if (most <= 0.0f)
				break;
			for (float& part : next)
				part /= most;
			axis = next;
		}
		float squared = 0.0f;
		for (const float part : axis)
			squared += part * part;
		float least = 0.0f;
		float most = 0.0f;
		for (const Point& point : points)
		{
			float along = 0.0f;
			for (u32 channel = 0; channel < 4; channel++)
				along += (point[channel] - middle[channel]) * axis[channel];
			least = std::min(least, along / squared);
			most = std::max(most, along / squared);
		}
		Point from;
		Point to;
		for (u32 channel = 0; channel < 4; channel++)
		{
			from[channel] = std::clamp(middle[channel] + axis[channel] * least, 0.0f, 255.0f);
			to[channel] = std::clamp(middle[channel] + axis[channel] * most, 0.0f, 255.0f);
		}
		Fit fit = Place(points, from, to, even_only);
		if (const auto ends = Refine(points, fit.places))
		{
			const Fit refined = Place(points, (*ends)[0], (*ends)[1], even_only);
			if (refined.error < fit.error)
				fit = refined;
		}
		// The first pixel's place has no highest bit.
		if (fit.places[0] >= Places / 2)
		{
			std::swap(fit.from, fit.to);
			for (u32& place : fit.places)
				place = Places - 1 - place;
		}

		BitWriter bits;
		bits.Put(1ull << ModeBit, ModeBit + 1);
		for (u32 channel = 0; channel < 4; channel++)
		{
			bits.Put(fit.from.high[channel], 7);
			bits.Put(fit.to.high[channel], 7);
		}
		bits.Put(fit.from.low, 1);
		bits.Put(fit.to.low, 1);
		for (u32 pixel = 0; pixel < Pixels; pixel++)
			bits.Put(fit.places[pixel], pixel == 0 ? 3 : 4);
		return bits.Block();
	}

	std::array<Colour, Pixels> UnpackBlock(const std::array<u8, BlockBytes>& block)
	{
		BitReader bits(block);
		bits.Take(ModeBit + 1);
		End from;
		End to;
		for (u32 channel = 0; channel < 4; channel++)
		{
			from.high[channel] = bits.Take(7);
			to.high[channel] = bits.Take(7);
		}
		from.low = bits.Take(1);
		to.low = bits.Take(1);
		std::array<Colour, Pixels> pixels;
		for (u32 pixel = 0; pixel < Pixels; pixel++)
		{
			const u32 place = bits.Take(pixel == 0 ? 3 : 4);
			for (u32 channel = 0; channel < 4; channel++)
				pixels[pixel][channel] = static_cast<u8>(Between(from.Value(channel), to.Value(channel), place));
		}
		return pixels;
	}

	void Pack(const std::span<const Colour> pixels, const u32 width, const u32 height, std::vector<u8>* const blocks)
	{
		blocks->reserve(blocks->size() + PictureBytes(width, height));
		for (u32 top = 0; top < height; top += BlockPixels)
		{
			for (u32 left = 0; left < width; left += BlockPixels)
			{
				std::array<Colour, Pixels> block;
				for (u32 pixel = 0; pixel < Pixels; pixel++)
				{
					const u32 x = std::min(left + pixel % BlockPixels, width - 1);
					const u32 y = std::min(top + pixel / BlockPixels, height - 1);
					block[pixel] = pixels[static_cast<size_t>(y) * width + x];
				}
				const std::array<u8, BlockBytes> packed = PackBlock(block);
				blocks->insert(blocks->end(), packed.begin(), packed.end());
			}
		}
	}
} // namespace AVPE::BlockCompression
