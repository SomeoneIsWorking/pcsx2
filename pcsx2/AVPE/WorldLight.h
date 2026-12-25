// Soft shade, shadows and glow on the game's 3D world, put on while the core draws a frame. Fork-local.

#pragma once

#include "AVPE/DepthLine.h"
#include "AVPE/WorldCamera.h"
#include "AVPE/WorldPasses.h"

#include "common/Pcsx2Defs.h"

#include <array>
#include <atomic>
#include <initializer_list>
#include <vector>

class GSTexture;

namespace AVPE
{
	// A frame is the solid world, then its mist and glow, then everything flat. Shade goes on the first, before any mist:
	// it multiplies, so what the game keeps black stays black. The glow goes on the finished world, under what is flat.
	class WorldLight final
	{
	public:
		static inline constexpr WorldCamera::Direction Up{0.0f, 0.0f, 1.0f};
		// The way to the light, the same all over a mission: up, and to the left and behind as it begins, so that shadows fall to the front.
		static inline constexpr WorldCamera::Direction Light{-0.451f, -0.634f, 0.628f};

		struct Draw
		{
			// In perspective and tested against the depth.
			bool world = false;
			bool writes_depth = false;
			// Laid on the ground, as the round shadows under units are.
			bool ground_mark = false;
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
			WorldCamera::Direction up{};
			std::array<float, 2> centre{};
			std::array<float, 2> focal{};
			// By which the distances were taken.
			DepthLine::Line line{};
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
		// Whether the graphics system can draw them.
		void SetPossible(const bool possible) { m_possible.store(possible, std::memory_order_relaxed); }
		// How many of these looks the player has on, 0 when they cannot be drawn.
		int Looks() const;
		bool IsOn() const { return Looks() > 0; }
		// So many of them go while the graphics card is too slow for them, the dearest first. What the player chose stays.
		void GiveWay(int looks);

		// GS thread, before each draw.
		void Before(const Draw& draw);
		bool WantsCorners() const { return (m_light_now > 0.0f || m_mist_now > 0.0f) && m_corner_draws < MostCornerDraws; }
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

		static void Run(WorldPass pass, std::initializer_list<GSTexture*> pictures, GSTexture* target, const WorldConstants& constants);
		WorldConstants Constants() const;
		void Fade();
		void PutShade();
		void PutGlow();

		std::atomic<bool> m_possible{true};
		std::atomic<bool> m_light{false};
		std::atomic<bool> m_soft_mist{false};
		std::atomic<bool> m_light_gives_way{false};
		std::atomic<bool> m_mist_gives_way{false};
		// How much of each there is, from 0 to 1, and how much giving way leaves.
		float m_light_left = 1.0f;
		float m_mist_left = 1.0f;
		float m_light_now = 0.0f;
		float m_mist_now = 0.0f;
		WorldCamera m_camera;
		Stage m_stage = Stage::Flat;
		Draw m_world;
		GSTexture* m_distance = nullptr;
		// What shone before the mist and flames, with its distance.
		GSTexture* m_before = nullptr;
		u32 m_corner_draws = 0;
		DepthLine m_depth_line;
		DepthLine::Line m_distance_line;
	};
} // namespace AVPE
