// The fight in a wide picture, on the game's side: which drawings may use the sides, and where the gauges go. Fork-local.

#pragma once

#include "CVS2/PassingShots.h"
#include "CVS2/WideFrame.h"

#include <array>

namespace CVS2
{
	// It changes what the game has made ready for drawing and nothing else: no place, limit or time of the fight.
	// The game's thread, all of it.
	class WideView final
	{
	public:
		// Whether the game's instruction at `pc` is one of those that call Step.
		static bool IsStep(u32 pc);
		void Step(u32 pc);

		static WideView& Process();

	private:
		using Matrix = std::array<std::array<float, 4>, 4>;
		// The game's camera a drawing goes through.
		enum class Camera
		{
			Other,
			// The stage, or the fighters, shots and effects in it.
			Stage,
			Gauges,
			// The diamonds that cover a change of screen.
			Wipe,
		};

		void BeginFight();
		void MarkScissor(u32 packet) const;
		// The gauges' camera is set.
		void KeepGaugeCamera();
		// The diamonds grow evenly about the middle until they cover the sides.
		void EnlargeWipe();
		void PlaceGauge(u32 work) const;
		void PlaceName(u32 text) const;
		// A plain rectangle over the whole original picture covers the wide one.
		void WidenRectangle(u32 corners) const;

		// The farthest column of the picture from the middle of the game's.
		float Reach() const;

		WideFrame m_frame;
		PassingShots m_shots;
		Camera m_camera = Camera::Other;
		Matrix m_to_screen{};
		Matrix m_to_flat_screen{};
	};
} // namespace CVS2
