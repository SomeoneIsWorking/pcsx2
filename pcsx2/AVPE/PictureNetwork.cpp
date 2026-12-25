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

		// One row of a layer. A row holds the features of its pixels one after the other, with an empty pixel at each end.
		struct Work
		{
			// Above, at and below it.
			std::array<const float*, 3> input;
			float* output;
			u32 inputs;
			u32 outputs;
			u32 width;
			const float* weights;
			const float* bias;
			// Null for the last layer.
			const float* slopes;
		};

		size_t RowSize(const u32 width, const u32 features)
		{
			return static_cast<size_t>(width + 2) * features;
		}

		// Adds what one place of the 3 by 3 gives to the group.
		template <u32 Pixels>
		[[gnu::always_inline]] inline void AddPlace(const Work& work, const float* weights, const float* const from, float* const output)
		{
			Lanes sums[Pixels][GroupLanes];
			for (u32 pixel = 0; pixel < Pixels; pixel++)
				for (u32 lane = 0; lane < GroupLanes; lane++)
					Load(sums[pixel][lane], output + pixel * work.outputs + lane * LaneCount);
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
			for (u32 pixel = 0; pixel < Pixels; pixel++)
				for (u32 lane = 0; lane < GroupLanes; lane++)
					std::memcpy(output + pixel * work.outputs + lane * LaneCount, &sums[pixel][lane], sizeof(Lanes));
		}

		// Place by place over the whole row, so that the weights in use stay in the processor's nearest memory.
		[[gnu::always_inline]] inline void ConvolveWith(const Work& work)
		{
			float* const output = work.output + work.outputs;
			for (u32 x = 0; x < work.width; x++)
				std::memcpy(output + static_cast<size_t>(x) * work.outputs, work.bias, work.outputs * sizeof(float));
			const float* weights = work.weights;
			for (u32 group = 0; group < work.outputs / Group; group++)
			{
				for (u32 place = 0; place < Around; place++, weights += static_cast<size_t>(work.inputs) * Group)
				{
					const float* const from = work.input[place / 3] + static_cast<size_t>(place % 3) * work.inputs;
					float* const to = output + static_cast<size_t>(group) * Group;
					u32 x = 0;
					for (; x + PixelsAtOnce <= work.width; x += PixelsAtOnce)
						AddPlace<PixelsAtOnce>(work, weights, from + static_cast<size_t>(x) * work.inputs, to + static_cast<size_t>(x) * work.outputs);
					for (; x < work.width; x++)
						AddPlace<1>(work, weights, from + static_cast<size_t>(x) * work.inputs, to + static_cast<size_t>(x) * work.outputs);
				}
			}
			if (!work.slopes)
				return;
			const Lanes nothing = {};
			for (u32 x = 0; x < work.width; x++)
			{
				for (u32 at = 0; at < work.outputs; at += LaneCount)
				{
					float* const feature = output + static_cast<size_t>(x) * work.outputs + at;
					Lanes sum;
					Lanes slope;
					Load(sum, feature);
					Load(slope, work.slopes + at);
					sum = sum < nothing ? sum * slope : sum;
					std::memcpy(feature, &sum, sizeof(sum));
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
		constexpr u32 RowsKept = 3;
		// Of each layer's input the last three rows. All layers go down the picture together, each a row behind the one before,
		// so that little memory is in use at a time: the game and the graphics card need the way to it.
		std::vector<std::vector<float>> kept;
		kept.reserve(m_layers.size());
		for (const Layer& layer : m_layers)
			kept.emplace_back(RowSize(width, layer.inputs) * RowsKept);
		const u32 outputs = m_layers.back().outputs;
		std::vector<float> last(RowSize(width, outputs));
		const std::vector<float> empty(RowSize(width, Features));
		const auto kept_row = [&kept, width, this](const u32 layer, const u32 y) { return kept[layer].data() + (y % RowsKept) * RowSize(width, m_layers[layer].inputs); };

		Picture made{.width = width * Times, .height = height * Times, .colours = {}};
		made.colours.resize(static_cast<size_t>(made.width) * made.height * 3);
		const auto put = [&](const u32 y) {
			for (u32 part = 0; part < Times; part++)
			{
				float* pixel = made.colours.data() + (static_cast<size_t>(y) * Times + part) * made.width * 3;
				for (u32 x = 0; x < made.width; x++, pixel += 3)
				{
					const float* const features = last.data() + static_cast<size_t>(x / Times + 1) * outputs;
					const float* const old = picture.colours.data() + (static_cast<size_t>(y) * width + x / Times) * 3;
					for (u32 colour = 0; colour < 3; colour++)
						pixel[colour] = old[colour] + features[colour * Times * Times + part * Times + x % Times];
				}
			}
		};

		for (u32 step = 0; step < height + Layers; step++)
		{
			if (stop())
				return std::nullopt;
			if (step < height)
				std::copy_n(picture.colours.data() + static_cast<size_t>(step) * width * 3, static_cast<size_t>(width) * 3, kept_row(0, step) + 3);
			for (u32 index = 0; index < Layers; index++)
			{
				if (step < index + 1 || step - index - 1 >= height)
					continue;
				const u32 y = step - index - 1;
				const Layer& layer = m_layers[index];
				const bool is_last = index + 1 == Layers;
				Convolve({.input = {y == 0 ? empty.data() : kept_row(index, y - 1), kept_row(index, y), y + 1 == height ? empty.data() : kept_row(index, y + 1)},
					.output = is_last ? last.data() : kept_row(index + 1, y),
					.inputs = layer.inputs,
					.outputs = layer.outputs,
					.width = width,
					.weights = layer.weights.data(),
					.bias = layer.bias.data(),
					.slopes = layer.slopes.empty() ? nullptr : layer.slopes.data()});
				if (is_last)
					put(y);
			}
		}
		return made;
	}
} // namespace AVPE
