// Tells WorldLight what the core is about to draw. Fork-local.

#include "AVPE/WorldLightDraws.h"

#include "AVPE/PlayerSettings.h"
#include "AVPE/WorldLight.h"
#include "AVPE/WorldTextureCache.h"
#include "GS/Renderers/Common/GSRenderer.h"

#include <cmath>
#include <vector>

namespace AVPE::WorldLightDraws
{
	namespace
	{
		constexpr s32 PictureWidth = 640;
		constexpr s32 PictureHeight = 448;

		bool WritesDepth(const GSDrawingContext& context)
		{
			const bool colour_only = context.TEST.ATE != 0 && context.TEST.ATST == ATST_NEVER && context.TEST.AFAIL == AFAIL_FB_ONLY;
			return context.ZBUF.ZMSK == 0 && !colour_only;
		}

		// Round shadows, blood and scorch marks are laid over the ground's own triangles, which reach past the mark's picture.
		// Mist, smoke and flames are squares, each of which shows the whole of its picture.
		bool IsGroundMark(const GSDrawingContext& context, const GSVertexTrace& trace)
		{
			const bool lies_over = context.ALPHA.A == 0 && context.ALPHA.B == 1 && context.ALPHA.C == 0 && context.ALPHA.D == 1;
			const float across = static_cast<float>(1u << context.TEX0.TW);
			const float down = static_cast<float>(1u << context.TEX0.TH);
			const bool reaches_past = trace.m_min.t.x < -1.0f || trace.m_min.t.y < -1.0f || trace.m_max.t.x > across + 1.0f || trace.m_max.t.y > down + 1.0f;
			return lies_over && reaches_past && !WritesDepth(context);
		}
	} // namespace

	void Before(GSTextureCache::Target* const colour, GSTextureCache::Target* const depth, const GSVertexTrace& trace, const std::span<const GSVertex> corners, GSHWDrawConfig* const config)
	{
		WorldLight& light = WorldLight::Process();
		config->world_distance = nullptr;
		if (!light.IsOn())
			return;
		const GSDrawingContext& context = *g_gs_renderer->m_context;
		WorldLight::Draw draw;
		if (colour && depth && WorldTextureCache::IsWorldDraw())
		{
			draw.world = true;
			draw.writes_depth = WritesDepth(context);
			draw.ground_mark = IsGroundMark(context, trace);
			draw.scale = colour->GetScale();
			draw.depth = depth->GetTexture();
		}
		draw.colour = colour ? colour->GetTexture() : nullptr;
		light.Before(draw);
		if (draw.world && light.WantsCorners())
		{
			std::vector<WorldLight::Corner> seen;
			for (const GSVertex& vertex : corners)
			{
				// What stands behind the camera has no place in the picture. Corners outside of the picture may come from the game's
				// cutting, and those are not quite where they should be.
				const s32 across = (static_cast<s32>(vertex.XYZ.X) - static_cast<s32>(context.XYOFFSET.OFX)) / 16;
				const s32 down = (static_cast<s32>(vertex.XYZ.Y) - static_cast<s32>(context.XYOFFSET.OFY)) / 16;
				if (vertex.RGBAQ.Q > 0.0f && vertex.RGBAQ.Q < 1.0f && across > 0 && across < PictureWidth && down > 0 && down < PictureHeight)
					seen.push_back({.depth = std::ldexp(static_cast<float>(vertex.XYZ.Z), -32), .nearness = vertex.RGBAQ.Q});
			}
			light.See(seen);
		}
		if (!draw.world || !g_gs_device->PrepareWorldPasses())
			return;
		const WorldLight::Shading shading = light.For(draw);
		config->cb_ps.WorldLight = GSVector4(shading.light[0], shading.light[1], shading.light[2], shading.relief);
		config->cb_ps.WorldMist = GSVector4(shading.mist, shading.up[0], shading.up[1], shading.up[2]);
		config->cb_ps.WorldFrame = GSVector4(shading.centre[0], shading.centre[1], 1.0f / shading.focal[0], 1.0f / shading.focal[1]);
		config->cb_ps.WorldLine = GSVector4(shading.line.offset, shading.line.factor, 0.0f, 0.0f);
		config->ps.world_relief = shading.relief > 0.0f && draw.writes_depth && config->tex && !config->pal && !config->ps.tex_is_fb;
		// What lies on the ground is as whole as the ground, and what is drawn over all has nothing in front of it to fade at.
		const bool behind_things = context.TEST.ZTE != 0 && (context.TEST.ZTST == ZTST_GEQUAL || context.TEST.ZTST == ZTST_GREATER);
		if (shading.mist > 0.0f && !draw.writes_depth && !draw.ground_mark && behind_things && light.Distance())
		{
			config->ps.world_mist = 1;
			config->world_distance = light.Distance();
		}
	}

	void EndFrame()
	{
		const bool possible = g_gs_device->HasWorldPasses();
		WorldLight::Process().SetPossible(possible);
		PlayerSettings::Process().CanLight(possible);
		WorldLight::Process().EndFrame();
	}
} // namespace AVPE::WorldLightDraws
