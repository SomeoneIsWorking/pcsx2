// Soft shade, shadows and glow on the game's 3D world, put on while the core draws a frame. Fork-local.

#include "AVPE/WorldLight.h"

#include "AVPE/WorldPasses.h"
#include "GS/Renderers/Common/GSDevice.h"

#include <algorithm>
#include <cmath>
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
		constexpr float RangeStrength = 0.16f;
		constexpr float ReliefStrength = 0.3f;
		constexpr float MistDepth = 0.7f;
		constexpr int GlowWidth = 320;
		constexpr int GlowHeight = 224;
		constexpr float GlowStep = 1.5f;
		// The same way all over a mission: from above, and the left and behind as it begins, so that shadows fall to the front.
		constexpr WorldCamera::Direction Light{-0.451f, 0.751f, -0.481f};
	} // namespace

	WorldLight::Step WorldLight::Next(const Stage stage, const Draw& draw)
	{
		if (!draw.world)
			return {.shade = stage == Stage::Solid, .finish = stage != Stage::Flat, .next = Stage::Flat};
		if (stage == Stage::Flat)
			return {.next = Stage::Solid};
		// The round shadows lie on the ground before the units stand on it.
		if (stage == Stage::Solid && !draw.writes_depth && !draw.round_shadow)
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
		return {.light = m_camera.Seen(Light), .centre = {MiddleAcross * draw.scale, MiddleDown * draw.scale}, .focal = {MiddleAcross * draw.scale * m_camera.across, HalfHeight * draw.scale * m_camera.down}, .relief = m_light.load(std::memory_order_relaxed) ? ReliefStrength : 0.0f, .mist = m_soft_mist.load(std::memory_order_relaxed) ? MistDepth : 0.0f};
	}

	void WorldLight::EndFrame()
	{
		Before({});
	}

	void WorldLight::Forget()
	{
		if (m_distance)
			g_gs_device->Recycle(m_distance);
		m_distance = nullptr;
		m_stage = Stage::Flat;
		m_corner_draws = 0;
		m_nearest = m_farthest = {};
	}

	void WorldLight::PutShade()
	{
		const float apart = m_nearest.depth - m_farthest.depth;
		if (!m_world.depth || !(apart > 0.0f) || !g_gs_device->PrepareWorldPasses())
			return;
		const Shading shading = For(m_world);
		WorldConstants constants;
		constants.depth_to_nearness[1] = (m_nearest.nearness - m_farthest.nearness) / apart;
		constants.depth_to_nearness[0] = m_farthest.depth - m_farthest.nearness / constants.depth_to_nearness[1];
		constants.centre = shading.centre;
		constants.focal = shading.focal;
		constants.smaller = std::max(1.0f, std::round(m_world.scale / ShadeScale));
		constants.shade_strength = ShadeStrength;
		constants.shadow_strength = ShadowStrength;
		constants.light = shading.light;

		const GSVector2i size = m_world.colour->GetSize();
		const int smaller = static_cast<int>(constants.smaller);
		m_distance = g_gs_device->CreateRenderTarget(size, GSTexture::Format::DepthColor, false);
		if (!m_distance)
			return;
		g_gs_device->RunWorldPass(WorldPass::Distance, m_world.depth, nullptr, m_distance, constants);
		if (!m_light.load(std::memory_order_relaxed))
			return;
		GSTexture* rough = g_gs_device->CreateRenderTarget(size.x / smaller, size.y / smaller, GSTexture::Format::UNorm8, false);
		GSTexture* soft = g_gs_device->CreateRenderTarget(size.x / smaller, size.y / smaller, GSTexture::Format::UNorm8, false);
		if (rough && soft)
		{
			g_gs_device->RunWorldPass(WorldPass::Shade, m_distance, nullptr, rough, constants);
			g_gs_device->RunWorldPass(WorldPass::Soften, rough, m_distance, soft, constants);
			g_gs_device->RunWorldPass(WorldPass::PutShade, soft, m_distance, m_world.colour, constants);
		}
		if (rough)
			g_gs_device->Recycle(rough);
		if (soft)
			g_gs_device->Recycle(soft);
	}

	void WorldLight::PutGlow()
	{
		if (!m_light.load(std::memory_order_relaxed) || !m_world.colour || !g_gs_device->PrepareWorldPasses())
			return;
		const GSVector2i size = m_world.colour->GetSize();
		GSTexture* const picture = g_gs_device->CreateRenderTarget(size, m_world.colour->GetFormat(), false);
		GSTexture* one = g_gs_device->CreateRenderTarget(GlowWidth, GlowHeight, GSTexture::Format::Color, false);
		GSTexture* other = g_gs_device->CreateRenderTarget(GlowWidth, GlowHeight, GSTexture::Format::Color, false);
		if (picture && one && other)
		{
			g_gs_device->CopyRect(m_world.colour, picture, m_world.colour->GetRect(), 0, 0);
			WorldConstants constants;
			constants.glow_strength = GlowStrength;
			constants.range_strength = RangeStrength;
			constants.blur = {1.0f / GlowWidth, 1.0f / GlowHeight};
			g_gs_device->RunWorldPass(WorldPass::Bright, picture, nullptr, one, constants);
			constants.texel = {1.0f / GlowWidth, 1.0f / GlowHeight};
			constants.blur = {GlowStep / GlowWidth, 0.0f};
			g_gs_device->RunWorldPass(WorldPass::Blur, one, nullptr, other, constants);
			constants.blur = {0.0f, GlowStep / GlowHeight};
			g_gs_device->RunWorldPass(WorldPass::Blur, other, nullptr, one, constants);
			constants.texel = {1.0f / static_cast<float>(size.x), 1.0f / static_cast<float>(size.y)};
			g_gs_device->RunWorldPass(WorldPass::PutGlow, picture, one, m_world.colour, constants);
		}
		for (GSTexture* const texture : {picture, one, other})
		{
			if (texture)
				g_gs_device->Recycle(texture);
		}
	}

	WorldLight& WorldLight::Process()
	{
		static WorldLight s_process_world_light;
		return s_process_world_light;
	}
} // namespace AVPE
