// Soft shade, shadows and glow on the game's 3D world, put on while the core draws a frame. Fork-local.

#include "AVPE/WorldLight.h"

#include "GS/Renderers/Common/GSDevice.h"

#include <lucent/log.h>

#include <algorithm>
#include <cmath>
#include <span>
#include <utility>

namespace AVPE
{
	namespace
	{
		// The picture's middle on the PS2, where the game's slot for the world puts it.
		constexpr float MiddleAcross = 320.0f;
		constexpr float MiddleDown = 216.0f;
		constexpr float HalfHeight = 224.0f;
		// The shade is worked out at about this many times the PS2's resolution, whatever the picture has.
		constexpr float ShadeScale = 1.5f;
		constexpr float ShadeStrength = 0.85f;
		constexpr float ShadowStrength = 0.38f;
		constexpr float GlowStrength = 0.55f;
		constexpr float LampStrength = 14.0f;
		constexpr float RangeStrength = 0.16f;
		constexpr float ReliefStrength = 0.3f;
		constexpr float MistDepth = 0.7f;
		constexpr int GlowWidth = 320;
		constexpr int GlowHeight = 224;
		constexpr float GlowStep = 1.5f;
		// Sixteen of the glow's pixels to a lamp, each way.
		constexpr int LampsAcross = 20;
		constexpr int LampsDown = 14;
		constexpr int LitWidth = 160;
		constexpr int LitHeight = 112;
		// So that a look that gives way, or comes back, does not jump.
		constexpr float FadeInAFrame = 1.0f / 20.0f;
		// The same way all over a mission: from above, and the left and behind as it begins, so that shadows fall to the front.
		constexpr WorldCamera::Direction Light{-0.451f, 0.751f, -0.481f};
	} // namespace

	WorldLight::Step WorldLight::Next(const Stage stage, const Draw& draw)
	{
		if (!draw.world)
			return {.shade = stage == Stage::Solid, .finish = stage != Stage::Flat, .next = Stage::Flat};
		if (stage == Stage::Flat)
			return {.next = Stage::Solid};
		// The marks lie on the ground before the units stand on it.
		if (stage == Stage::Solid && !draw.writes_depth && !draw.ground_mark)
			return {.shade = true, .next = Stage::SeeThrough};
		return {.next = stage};
	}

	void WorldLight::See(const std::vector<Corner>& corners)
	{
		for (const Corner& corner : corners)
		{
			if (m_nearest.nearness == 0.0f)
				m_nearest = m_farthest = corner;
			if (corner.nearness > m_nearest.nearness)
				m_nearest = corner;
			if (corner.nearness < m_farthest.nearness)
				m_farthest = corner;
		}
		m_corner_draws++;
	}

	void WorldLight::Before(const Draw& draw)
	{
		const bool other_picture = m_stage != Stage::Flat && draw.colour != m_world.colour;
		const Step step = Next(m_stage, other_picture ? Draw{} : draw);
		if (step.shade)
			PutShade();
		if (step.finish)
		{
			PutGlow();
			Forget();
		}
		const Stage before = m_stage;
		m_stage = other_picture && draw.world ? Stage::Solid : step.next;
		// One camera for a whole frame.
		if (m_stage == Stage::Solid && (before != Stage::Solid || other_picture))
			m_camera = WorldCamera::Now();
		if (draw.world)
			m_world = draw;
	}

	WorldLight::Shading WorldLight::For(const Draw& draw) const
	{
		return {.light = m_camera.Seen(Light), .centre = {MiddleAcross * draw.scale, MiddleDown * draw.scale}, .focal = {MiddleAcross * draw.scale * m_camera.across, HalfHeight * draw.scale * m_camera.down}, .relief = ReliefStrength * m_light_now, .mist = MistDepth * m_mist_now};
	}

	void WorldLight::EndFrame()
	{
		Before({});
		Fade();
	}

	void WorldLight::Forget()
	{
		if (m_distance)
			g_gs_device->Recycle(m_distance);
		if (m_before)
			g_gs_device->Recycle(m_before);
		m_distance = m_before = nullptr;
		m_stage = Stage::Flat;
		m_corner_draws = 0;
		m_nearest = m_farthest = {};
	}

	void WorldLight::Run(const WorldPass pass, const std::initializer_list<GSTexture*> pictures, GSTexture* const target, const WorldConstants& constants)
	{
		g_gs_device->RunWorldPass(pass, std::span(pictures.begin(), pictures.size()), target, constants);
	}

	WorldConstants WorldLight::Constants() const
	{
		const Shading shading = For(m_world);
		WorldConstants constants;
		constants.centre = shading.centre;
		constants.focal = shading.focal;
		constants.light = shading.light;
		constants.smaller = std::max(1.0f, std::round(m_world.scale / ShadeScale));
		constants.shade_strength = ShadeStrength * m_light_now;
		constants.shadow_strength = ShadowStrength * m_light_now;
		constants.glow_strength = GlowStrength * m_light_now;
		constants.lamp_strength = LampStrength * m_light_now;
		constants.range_strength = RangeStrength * m_light_now;
		return constants;
	}

	void WorldLight::PutShade()
	{
		const float apart = m_nearest.depth - m_farthest.depth;
		if ((m_light_now <= 0.0f && m_mist_now <= 0.0f) || !m_world.depth || !(apart > 0.0f) || !g_gs_device->PrepareWorldPasses())
			return;
		WorldConstants constants = Constants();
		constants.depth_to_nearness[1] = (m_nearest.nearness - m_farthest.nearness) / apart;
		constants.depth_to_nearness[0] = m_farthest.depth - m_farthest.nearness / constants.depth_to_nearness[1];

		const GSVector2i size = m_world.colour->GetSize();
		const int smaller = static_cast<int>(constants.smaller);
		m_distance = g_gs_device->CreateRenderTarget(size, GSTexture::Format::DepthColor, false);
		if (!m_distance)
			return;
		Run(WorldPass::Distance, {m_world.depth}, m_distance, constants);
		if (m_light_now <= 0.0f)
			return;
		GSTexture* rough = g_gs_device->CreateRenderTarget(size.x / smaller, size.y / smaller, GSTexture::Format::UNorm8, false);
		GSTexture* soft = g_gs_device->CreateRenderTarget(size.x / smaller, size.y / smaller, GSTexture::Format::UNorm8, false);
		if (rough && soft)
		{
			Run(WorldPass::Shade, {m_distance}, rough, constants);
			Run(WorldPass::Soften, {rough, m_distance}, soft, constants);
			Run(WorldPass::PutShade, {soft, m_distance}, m_world.colour, constants);
		}
		if (rough)
			g_gs_device->Recycle(rough);
		if (soft)
			g_gs_device->Recycle(soft);
		m_before = g_gs_device->CreateRenderTarget(GlowWidth, GlowHeight, GSTexture::Format::ColorHDR, false);
		if (m_before)
		{
			constants.blur = {1.0f / GlowWidth, 1.0f / GlowHeight};
			Run(WorldPass::ShinesBefore, {m_world.colour, m_distance}, m_before, constants);
		}
	}

	void WorldLight::PutGlow()
	{
		if (m_light_now <= 0.0f || !m_world.colour || !m_distance || !m_before || !g_gs_device->PrepareWorldPasses())
			return;
		const GSVector2i size = m_world.colour->GetSize();
		GSTexture* const picture = g_gs_device->CreateRenderTarget(size, m_world.colour->GetFormat(), false);
		GSTexture* const one = g_gs_device->CreateRenderTarget(GlowWidth, GlowHeight, GSTexture::Format::Color, false);
		GSTexture* const other = g_gs_device->CreateRenderTarget(GlowWidth, GlowHeight, GSTexture::Format::Color, false);
		GSTexture* const lamps = g_gs_device->CreateRenderTarget(LampsAcross, LampsDown, GSTexture::Format::ColorHDR, false);
		GSTexture* const lit = g_gs_device->CreateRenderTarget(LitWidth, LitHeight, GSTexture::Format::ColorHDR, false);
		if (picture && one && other && lamps && lit)
		{
			g_gs_device->CopyRect(m_world.colour, picture, m_world.colour->GetRect(), 0, 0);
			WorldConstants constants = Constants();
			constants.light = m_camera.Seen({0.0f, 1.0f, 0.0f});
			constants.blur = {1.0f / GlowWidth, 1.0f / GlowHeight};
			Run(WorldPass::Bright, {picture}, one, constants);
			Run(WorldPass::Lamps, {one, m_before}, lamps, constants);
			constants.texel = {1.0f / LitWidth, 1.0f / LitHeight};
			Run(WorldPass::LampLight, {lamps, m_distance}, lit, constants);
			constants.texel = {1.0f / GlowWidth, 1.0f / GlowHeight};
			constants.blur = {GlowStep / GlowWidth, 0.0f};
			Run(WorldPass::Blur, {one}, other, constants);
			constants.blur = {0.0f, GlowStep / GlowHeight};
			Run(WorldPass::Blur, {other}, one, constants);
			constants.texel = {1.0f / static_cast<float>(size.x), 1.0f / static_cast<float>(size.y)};
			Run(WorldPass::PutGlow, {picture, one, lit, m_distance}, m_world.colour, constants);
		}
		for (GSTexture* const texture : {picture, one, other, lamps, lit})
		{
			if (texture)
				g_gs_device->Recycle(texture);
		}
	}

	void WorldLight::GiveWay(const int looks)
	{
		// The light costs the most.
		const bool light = m_light.load(std::memory_order_relaxed) && looks > 0;
		const bool mist = looks > Looks() - (m_soft_mist.load(std::memory_order_relaxed) ? 1 : 0);
		const bool light_changes = m_light_gives_way.exchange(light, std::memory_order_relaxed) != light;
		const bool mist_changes = m_mist_gives_way.exchange(mist, std::memory_order_relaxed) != mist;
		if (light_changes || mist_changes)
			lucent::info("avpe-light", "for the graphics card: light {}, soft mist {}", light ? "left out" : "stays", mist ? "left out" : "stays");
	}

	int WorldLight::Looks() const
	{
		if (!m_possible.load(std::memory_order_relaxed))
			return 0;
		return (m_light.load(std::memory_order_relaxed) ? 1 : 0) + (m_soft_mist.load(std::memory_order_relaxed) ? 1 : 0);
	}

	void WorldLight::Fade()
	{
		// What the player switches is there or gone at once.
		const auto fade = [](float& left, const std::atomic<bool>& on, const std::atomic<bool>& gives_way) {
			left = std::clamp(left + (gives_way.load(std::memory_order_relaxed) ? -FadeInAFrame : FadeInAFrame), 0.0f, 1.0f);
			return on.load(std::memory_order_relaxed) ? left : 0.0f;
		};
		m_light_now = fade(m_light_left, m_light, m_light_gives_way);
		m_mist_now = fade(m_mist_left, m_soft_mist, m_mist_gives_way);
	}

	WorldLight& WorldLight::Process()
	{
		static WorldLight s_process_world_light;
		return s_process_world_light;
	}
} // namespace AVPE
