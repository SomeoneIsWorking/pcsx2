// Enlarges a picture four times with a small neural network. Fork-local.

#pragma once

#include "common/Pcsx2Defs.h"

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace AVPE
{
	// Real-ESRGAN's "general x4v3" (SRVGGNetCompact): 33 convolutions of 3 by 3 with 64 features and a last one of 48, which
	// are the 16 pixels made of each. It runs on the processor, on the calling thread.
	class PictureNetwork final
	{
	public:
		static inline constexpr u32 Times = 4;
		static inline constexpr u32 Features = 64;
		static inline constexpr u32 Layers = 34;
		static inline constexpr u32 LastFeatures = 3 * Times * Times;

		// Red, green and blue from 0 to 1, row by row.
		struct Picture
		{
			u32 width = 0;
			u32 height = 0;
			std::vector<float> colours;
		};

		// The file tools/export_picture_network.py writes: half floats, layer by layer.
		static std::optional<PictureNetwork> Read(std::span<const u8> file);
		static size_t FileSize();

		// Nothing if stop came true, which is asked between the layers.
		std::optional<Picture> Enlarge(const Picture& picture, const std::function<bool()>& stop) const;

	private:
		struct Layer
		{
			u32 inputs = 0;
			u32 outputs = 0;
			// In groups of outputs: for each place of the 3 by 3 and each input the group's weights.
			std::vector<float> weights;
			std::vector<float> bias;
			// What is left of a negative value.
			std::vector<float> slopes;
		};

		std::vector<Layer> m_layers;
	};
} // namespace AVPE
