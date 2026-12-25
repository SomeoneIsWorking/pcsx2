// Shades plants and other decor by the fog of war at each corner, as the game shades the ground. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "common/Pcsx2Defs.h"

#include <array>
#include <atomic>
#include <optional>
#include <span>
#include <vector>

struct GSVertex;

namespace AVPE
{
	// The game gives a whole model the light of the one place it stands at, so a group of bushes is black until that place is seen.
	// Here such a model is made with its full light and a mark, and the light of the ground below is put on each corner before
	// it is drawn. The guest's own colours, its fog and its saves stay as they are.
	class DecorFog final
	{
	public:
		using Colour = std::array<float, 3>;
		using Point = std::array<float, 3>;

		// PS2ProcessVerts, once it has decided by the light's opacity whether the model fades and before it takes the light.
		static inline constexpr u32 LightPc = Symbol::PS2ProcessVerts__FP10PS2SubMeshP8MaterialfPC8CVector4R7CVectori + 0xA8C;
		static constexpr bool ShouldInstrumentEePc(const u32 pc) { return pc == LightPc; }

		// A marked model's draws have this bit in the GS's ALPHA register. The GS does not use it and the game never sets it.
		static inline constexpr u32 BlendMark = 0x4000;
		static constexpr bool IsMarked(const u32 blend) { return (blend & BlendMark) != 0; }

		// The fog as the game keeps it: for each corner of the ground when its light is gone, or less than 0 where nobody was.
		struct Fog
		{
			// How much light a corner of the ground has: 0 for never seen, 1 for seen before, 255 for seen now.
			static u8 LightOf(float until, float now);

			std::vector<u8> light;
			s32 across = 0;
			s32 down = 0;
			float left = 0.0f;
			float top = 0.0f;
			Colour seen_now{};
			Colour never_seen{};
			Colour seen_before{};

			// Between the corners as on the ground.
			Colour At(float x, float y) const;
		};

		// From the GS's coordinates back to the world.
		struct View
		{
			static std::optional<View> From(const std::array<float, 24>& slot);
			Point World(float across, float down, float depth) const;

			std::array<float, 16> to_world{};
			Point scale{};
			Point origin{};
		};

		struct Frame
		{
			Fog fog;
			View view;
		};

		// EE thread. Whether to do it from the next model on.
		void TurnOn(const bool on) { m_on.store(on, std::memory_order_relaxed); }
		void BeginNode(u32 node);
		void EndNode() { m_decor = false; }
		// At LightPc: the stack and the pointer to the light the model gets. Marks the model and returns the pointer to use instead.
		std::optional<u32> LightFor(u32 stack, u32 light);
		// The frame is made and the GS gets it next.
		void EndFrame();

		// GS thread.
		void Show(Frame frame) { m_frame = std::move(frame); }
		// The corners of a marked draw, once each.
		void Shade(std::span<GSVertex> corners);
		static void Shade(std::span<GSVertex> corners, const Frame& frame);

		static DecorFog& Process();

	private:
		std::atomic<bool> m_on{false};
		bool m_decor = false;
		// Whether a model of this frame is marked, and whether the GS has a frame's fog.
		bool m_any = false;
		bool m_shown = false;
		// GS thread.
		std::optional<Frame> m_frame;
	};
} // namespace AVPE
