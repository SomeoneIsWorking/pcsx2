// Enlarges a picture four times with a small neural network. Fork-local.

#include "AVPE/PictureNetwork.h"

#include "cpuinfo.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>

namespace AVPE
{
	namespace
	{
		// The compiler makes one or two of the processor's registers of it.
		using Lanes = float __attribute__((vector_size(32)));
		constexpr u32 LaneCount = 8;
		constexpr u32 GroupLanes = 4;
		constexpr u32 Group = LaneCount * GroupLanes;
		constexpr u32 PixelsAtOnce = 3;
		constexpr u32 Around = 9;

		// The numbers lie anywhere in memory.
		[[gnu::always_inline]] inline void Load(Lanes& lanes, const float* const from)
		{
			std::memcpy(&lanes, from, sizeof(lanes));
		}

		struct Work
		{
			const float* input;
			float* output;
			u32 inputs;
			u32 outputs;
			u32 width;
			u32 height;
			const float* weights;
			const float* bias;
			// Null for the last layer.
			const float* slopes;
		};

		// A picture of features with one empty pixel around it.
		size_t PaddedSize(const u32 width, const u32 height, const u32 features)
		{
			return static_cast<size_t>(width + 2) * (height + 2) * features;
		}

		template <u32 Pixels>
		[[gnu::always_inline]] inline void ConvolvePixels(const Work& work, const u32 group, const float* const centre, float* const output)
		{
			Lanes sums[Pixels][GroupLanes];
			for (u32 pixel = 0; pixel < Pixels; pixel++)
				for (u32 lane = 0; lane < GroupLanes; lane++)
					Load(sums[pixel][lane], work.bias + group * Group + lane * LaneCount);
			const float* weights = work.weights + static_cast<size_t>(group) * Around * work.inputs * Group;
			const ptrdiff_t row = static_cast<ptrdiff_t>(work.width + 2) * work.inputs;
			for (ptrdiff_t y = -1; y <= 1; y++)
			{
				for (ptrdiff_t x = -1; x <= 1; x++)
				{
					const float* const from = centre + y * row + x * static_cast<ptrdiff_t>(work.inputs);
					for (u32 input = 0; input < work.inputs; input++, weights += Group)
					{
						Lanes weight[GroupLanes];
						for (u32 lane = 0; lane < GroupLanes; lane++)
							Load(weight[lane], weights + lane * LaneCount);
						for (u32 pixel = 0; pixel < Pixels; pixel++)
						{
							const float value = from[pixel * work.inputs + input];
							for (u32 lane = 0; lane < GroupLanes; lane++)
							{
#pragma clang fp contract(fast)
								sums[pixel][lane] += weight[lane] * value;
							}
						}
					}
				}
			}
			const Lanes nothing = {};
			for (u32 pixel = 0; pixel < Pixels; pixel++)
			{
				for (u32 lane = 0; lane < GroupLanes; lane++)
				{
					Lanes& sum = sums[pixel][lane];
					const size_t at = group * Group + lane * LaneCount;
					if (work.slopes)
					{
						Lanes slope;
						Load(slope, work.slopes + at);
						sum = sum < nothing ? sum * slope : sum;
					}
					std::memcpy(output + pixel * work.outputs + at, &sum, sizeof(sum));
				}
			}
		}

		[[gnu::always_inline]] inline void ConvolveWith(const Work& work)
		{
			for (u32 group = 0; group < work.outputs / Group; group++)
			{
				for (u32 y = 0; y < work.height; y++)
				{
					const size_t first = static_cast<size_t>(y + 1) * (work.width + 2) + 1;
					const float* const centre = work.input + first * work.inputs;
					float* const output = work.output + first * work.outputs;
					u32 x = 0;
					for (; x + PixelsAtOnce <= work.width; x += PixelsAtOnce)
						ConvolvePixels<PixelsAtOnce>(work, group, centre + static_cast<size_t>(x) * work.inputs, output + static_cast<size_t>(x) * work.outputs);
					for (; x < work.width; x++)
						ConvolvePixels<1>(work, group, centre + static_cast<size_t>(x) * work.inputs, output + static_cast<size_t>(x) * work.outputs);
				}
			}
		}

#if defined(__x86_64__) || defined(_M_X64)
		[[gnu::target("avx2,fma")]] void ConvolveAvx2(const Work& work)
		{
			ConvolveWith(work);
		}
#endif

		void ConvolvePlain(const Work& work)
		{
			ConvolveWith(work);
		}

		void Convolve(const Work& work)
		{
#if defined(__x86_64__) || defined(_M_X64)
			static const bool s_avx2 = cpuinfo_initialize() && cpuinfo_has_x86_avx2() && cpuinfo_has_x86_fma3();
			if (s_avx2)
				return ConvolveAvx2(work);
#endif
			ConvolvePlain(work);
		}

		float FromHalf(const u16 half)
		{
			const u32 sign = static_cast<u32>(half & 0x8000) << 16;
			const u32 exponent = (half >> 10) & 0x1F;
			const u32 fraction = half & 0x3FF;
			if (exponent == 0)
				return std::bit_cast<float>(sign | std::bit_cast<u32>(static_cast<float>(fraction) * 0x1p-24f));
			return std::bit_cast<float>(sign | ((exponent + 112) << 23) | (fraction << 13));
		}

		u32 InputsOf(const u32 layer)
		{
			return layer == 0 ? 3 : PictureNetwork::Features;
		}

		u32 OutputsOf(const u32 layer)
		{
			return layer + 1 == PictureNetwork::Layers ? PictureNetwork::LastFeatures : PictureNetwork::Features;
		}

		u32 ToWholeGroups(const u32 outputs)
		{
			return (outputs + Group - 1) / Group * Group;
		}
	} // namespace

	size_t PictureNetwork::FileSize()
	{
		size_t numbers = 0;
		for (u32 layer = 0; layer < Layers; layer++)
			numbers += static_cast<size_t>(OutputsOf(layer)) * (Around * InputsOf(layer) + (layer + 1 == Layers ? 1 : 2));
		return numbers * sizeof(u16);
	}

	std::optional<PictureNetwork> PictureNetwork::Read(const std::span<const u8> file)
	{
		if (file.size() != FileSize())
			return std::nullopt;
		size_t place = 0;
		const auto next = [&file, &place] {
			u16 half = 0;
			std::memcpy(&half, file.data() + place, sizeof(half));
			place += sizeof(half);
			return FromHalf(half);
		};
		PictureNetwork network;
		for (u32 index = 0; index < Layers; index++)
		{
			Layer& layer = network.m_layers.emplace_back();
			layer.inputs = InputsOf(index);
			const u32 outputs = OutputsOf(index);
			layer.outputs = ToWholeGroups(outputs);
			layer.weights.resize(static_cast<size_t>(layer.outputs) * Around * layer.inputs);
			layer.bias.resize(layer.outputs);
			for (u32 output = 0; output < outputs; output++)
				for (u32 input = 0; input < layer.inputs; input++)
					for (u32 at = 0; at < Around; at++)
						layer.weights[(static_cast<size_t>(output / Group) * Around + at) * layer.inputs * Group + input * Group + output % Group] = next();
			for (u32 output = 0; output < outputs; output++)
				layer.bias[output] = next();
			if (index + 1 == Layers)
				break;
			layer.slopes.resize(layer.outputs);
			for (u32 output = 0; output < outputs; output++)
				layer.slopes[output] = next();
		}
		return network;
	}

	std::optional<PictureNetwork::Picture> PictureNetwork::Enlarge(const Picture& picture, const std::function<bool()>& stop) const
	{
		const u32 width = picture.width;
		const u32 height = picture.height;
		std::vector<float> input(PaddedSize(width, height, 3));
		for (u32 y = 0; y < height; y++)
			std::copy_n(picture.colours.data() + static_cast<size_t>(y) * width * 3, static_cast<size_t>(width) * 3, input.data() + (static_cast<size_t>(y + 1) * (width + 2) + 1) * 3);
		std::vector<float> output;
		for (const Layer& layer : m_layers)
		{
			if (stop())
				return std::nullopt;
			// Empty around it, whatever the last layer left there.
			output.assign(PaddedSize(width, height, layer.outputs), 0.0f);
			Convolve({input.data(), output.data(), layer.inputs, layer.outputs, width, height, layer.weights.data(), layer.bias.data(), layer.slopes.empty() ? nullptr : layer.slopes.data()});
			std::swap(input, output);
		}

		const u32 outputs = m_layers.back().outputs;
		Picture made{.width = width * Times, .height = height * Times, .colours = {}};
		made.colours.resize(static_cast<size_t>(made.width) * made.height * 3);
		for (u32 y = 0; y < made.height; y++)
		{
			for (u32 x = 0; x < made.width; x++)
			{
				const float* const features = input.data() + (static_cast<size_t>(y / Times + 1) * (width + 2) + x / Times + 1) * outputs;
				const float* const old = picture.colours.data() + (static_cast<size_t>(y / Times) * width + x / Times) * 3;
				float* const pixel = made.colours.data() + (static_cast<size_t>(y) * made.width + x) * 3;
				for (u32 colour = 0; colour < 3; colour++)
					pixel[colour] = old[colour] + features[colour * Times * Times + (y % Times) * Times + x % Times];
			}
		}
		return made;
	}
} // namespace AVPE
