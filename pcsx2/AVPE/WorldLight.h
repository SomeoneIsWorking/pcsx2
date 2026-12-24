// Soft shade, shadows and glow on the game's 3D world, put on while the core draws a frame. Fork-local.

#pragma once

#include "AVPE/WorldCamera.h"

#include "common/Pcsx2Defs.h"

#include <array>
#include <atomic>
#include <vector>

class GSTexture;

namespace AVPE
{
	// A frame is the solid world, then its mist and glow, then everything flat. Shade goes on the first, before any mist:
	// it multiplies, so what the game keeps black stays black. The glow goes on the finished world, under what is flat.
	class WorldLight final
	{
	public:
		struct Draw
		{
			// In perspective and tested against the depth.
			bool world = false;
			bool writes_depth = false;
			// Every corner has the alpha of the round shadows the game puts under units.
			bool round_shadow = false;
			float scale = 1.0f;
			GSTexture* colour = nullptr;
			GSTexture* depth = nullptr;
		};

		// One corner of the world: its depth as in the depth picture, and one over its distance.
		struct Corner
		{
			float depth = 0.0f;
			float nearness = 0.0f;
		};

		// What a frame has come to.
		enum class Stage : u8
		{
			Flat,
			Solid,
			SeeThrough,
		};
		struct Step
		{
			bool shade = false;
			bool finish = false;
			Stage next = Stage::Flat;
		};
		static Step Next(Stage stage, const Draw& draw);

		// For the shader of one draw, all as the camera sees it.
		struct Shading
		{
			WorldCamera::Direction light{};
			std::array<float, 2> centre{};
			std::array<float, 2> focal{};
			// 0 for none.
			float relief = 0.0f;
			// How deep mist fades at what stands in it, in the world's units; 0 for as on the PS2.
			float mist = 0.0f;
		};

		// Any thread.
		void TurnOn(const bool light, const bool soft_mist)
		{
			m_light.store(light, std::memory_order_relaxed);
			m_soft_mist.store(soft_mist, std::memory_order_relaxed);
		}
		bool IsOn() const { return m_light.load(std::memory_order_relaxed) || m_soft_mist.load(std::memory_order_relaxed); }

		// GS thread, before each draw.
		void Before(const Draw& draw);
		bool WantsCorners() const { return IsOn() && m_corner_draws < MostCornerDraws; }
		void See(const std::vector<Corner>& corners);
		// Before a frame is shown.
		void EndFrame();
		Shading For(const Draw& draw) const;
		// The distance of the solid world, while its mist is drawn; else null.
		GSTexture* Distance() const { return m_distance; }
		// The textures go, with the device or the settings.
		void Forget();

		static WorldLight& Process();

	private:
		static inline constexpr u32 MostCornerDraws = 8;

		void PutShade();
		void PutGlow();

		std::atomic<bool> m_light{false};
		std::atomic<bool> m_soft_mist{false};
		WorldCamera m_camera;
		Stage m_stage = Stage::Flat;
		Draw m_world;
		GSTexture* m_distance = nullptr;
		u32 m_corner_draws = 0;
		Corner m_nearest;
		Corner m_farthest;
	};
} // namespace AVPE
