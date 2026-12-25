// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+
// Not for a release: what each draw of a few frames leaves of one square of the picture.
#pragma once
#include "GS/GSPerfMon.h"
#include "GS/Renderers/Common/GSDevice.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <vector>
namespace DrawProbe
{
	inline std::atomic<int> s_frames{0};
	inline constexpr int Size = 96;
	inline FILE* s_bytes = nullptr;
	inline FILE* s_words = nullptr;
	inline int s_x = 1240, s_y = 908;
	inline u64 s_frame = 0;
	inline u32 s_count = 0;
	inline std::vector<u8> s_last[2];

	inline bool Active(const GSHWDrawConfig& c)
	{
		if (s_frames <= 0)
			return false;
		if (g_perfmon.GetFrame() != s_frame)
		{
			if (s_frame && --s_frames <= 0)
				return false;
			s_frame = g_perfmon.GetFrame();
		}
		if (!s_bytes)
		{
			if (const char* const at = std::getenv("AVPE_PROBE_AT"))
				std::sscanf(at, "%d,%d", &s_x, &s_y);
			s_bytes = std::fopen("probe.bin", "wb");
			s_words = std::fopen("probe.txt", "w");
		}
		return c.rt && c.rt->GetWidth() >= 1900 && c.rt->GetHeight() >= s_y + Size && c.rt->GetFormat() == GSTexture::Format::Color &&
			c.drawarea.x < s_x + Size && c.drawarea.z > s_x && c.drawarea.y < s_y + Size && c.drawarea.w > s_y;
	}

	inline u32 Keep(GSTexture* const texture, const int which)
	{
		const GSVector4i to(0, 0, Size, Size), from(s_x, s_y, s_x + Size, s_y + Size);
		static std::unique_ptr<GSDownloadTexture> copies[2];
		auto& copy = copies[which];
		if (!copy || copy->GetFormat() != texture->GetFormat())
			copy = g_gs_device->CreateDownloadTexture(Size, Size, texture->GetFormat());
		copy->CopyFromTexture(to, texture, from, 0);
		copy->Flush();
		copy->Map(to);
		std::vector<u8> now(Size * Size * 4);
		for (int y = 0; y < Size; y++)
			std::memcpy(&now[y * Size * 4], copy->GetMapPointer() + y * copy->GetMapPitch(), Size * 4);
		copy->Unmap();
		u32 changed = 0;
		if (s_last[which].size() == now.size())
			for (size_t i = 0; i < now.size(); i += 4)
				changed += std::memcmp(&now[i], &s_last[which][i], 4) != 0;
		else
			changed = Size * Size;
		std::fwrite(now.data(), 1, now.size(), s_bytes);
		s_last[which] = std::move(now);
		return changed;
	}

	template <typename V, typename X>
	void After(const GSHWDrawConfig& c, const V& vt, const X& context, const GSVertex* const v, const u16* const index, const u32 indices, const int n)
	{
		const u32 colour = Keep(c.rt, 0);
		const u32 depth = c.ds ? Keep(c.ds, 1) : 0;
		std::fprintf(s_words,
			"%u frame %llu draw %d rt %p ds %d prim %d colour %u depth %u ztst %u zwe %u zfloor %u zclamp %u | tfx %u tcc %u atst %u afail %u date %u ltf %u wms %u wmt %u aem %u pal %u fog %u iip %u fst %u fmt %u dstfmt %u | "
			"blend %u src %u dst %u op %u const %u hw %u abcd %u%u%u%u sw a_masked %u colclip %u,%u dither %u pabe %u mask %x fbmask %u | second %u atst %u aref %f mask %x zwe %u ztst %u | multipass %u barrier %u %u | tex %d %dx%d mips %d sampler %x tw %u th %u | "
			"TEST %llx ALPHA %llx zeq %d stq q %d min %f %f %f %f max %f %f %f %f\n",
			s_count, static_cast<unsigned long long>(s_frame), n, static_cast<void*>(c.rt), c.ds != nullptr, static_cast<int>(vt.m_primclass), colour, depth, c.depth.ztst, c.depth.zwe, c.ps.zfloor, c.ps.zclamp,
			c.ps.tfx, c.ps.tcc, static_cast<u32>(c.ps.atst), static_cast<u32>(c.ps.afail), static_cast<u32>(c.ps.date), c.ps.ltf, c.ps.wms, c.ps.wmt, static_cast<u32>(c.ps.aem), static_cast<u32>(c.ps.pal_fmt), c.ps.fog, c.ps.iip, c.ps.fst, static_cast<u32>(c.ps.aem_fmt), static_cast<u32>(c.ps.dst_fmt),
			c.blend.enable, c.blend.src_factor, c.blend.dst_factor, c.blend.op, c.blend.constant, static_cast<u32>(c.ps.blend_hw), c.ps.blend_a, c.ps.blend_b, c.ps.blend_c, c.ps.blend_d, c.ps.a_masked, c.ps.colclip, c.ps.colclip_hw, c.ps.dither, c.ps.pabe, c.colormask.wrgba, c.ps.fbmask,
			c.alpha_second_pass.enable, static_cast<u32>(c.alpha_second_pass.ps.atst), c.cb_ps.FogColor_AREF.a, c.alpha_second_pass.colormask.wrgba, c.alpha_second_pass.depth.zwe, c.alpha_second_pass.depth.ztst,
			c.blend_multi_pass.enable, c.require_one_barrier, c.require_full_barrier,
			c.tex != nullptr, c.tex ? c.tex->GetWidth() : 0, c.tex ? c.tex->GetHeight() : 0, c.tex ? c.tex->GetMipmapLevels() : 0, static_cast<u32>(c.sampler.key), static_cast<u32>(context.TEX0.TW), static_cast<u32>(context.TEX0.TH),
			static_cast<unsigned long long>(context.TEST.U64), static_cast<unsigned long long>(context.ALPHA.U64), static_cast<int>(vt.m_eq.z), static_cast<int>(vt.m_eq.q),
			vt.m_min.p.x, vt.m_min.p.y, vt.m_min.p.z, vt.m_min.t.x, vt.m_max.p.x, vt.m_max.p.y, vt.m_max.p.z, vt.m_max.t.x);
		const int step = vt.m_primclass == GS_TRIANGLE_CLASS ? 3 : 2;
		if (colour + depth)
			for (u32 i = 0, shown = 0; i + step <= indices && shown < 60; i += step)
			{
				float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
				float px[3], py[3];
				for (int k = 0; k < step; k++)
				{
					const GSVertex& p = v[index[i + k]];
					px[k] = (static_cast<int>(p.XYZ.X) - static_cast<int>(context.XYOFFSET.OFX)) / 16.0f * 3.0f;
					py[k] = (static_cast<int>(p.XYZ.Y) - static_cast<int>(context.XYOFFSET.OFY)) / 16.0f * 3.0f;
					x0 = std::min(x0, px[k]); x1 = std::max(x1, px[k]); y0 = std::min(y0, py[k]); y1 = std::max(y1, py[k]);
				}
				if (x1 < s_x || x0 > s_x + Size || y1 < s_y || y0 > s_y + Size)
					continue;
				shown++;
				std::fprintf(s_words, "  t");
				for (int k = 0; k < step; k++)
				{
					const GSVertex& p = v[index[i + k]];
					std::fprintf(s_words, " [%.4f %.4f z %u st %.9g %.9g q %.9g uv %u %u c %08x f %u]", px[k], py[k], p.XYZ.Z, p.ST.S, p.ST.T, p.RGBAQ.Q, p.U, p.V, p.RGBAQ.U32[0], p.FOG);
				}
				std::fprintf(s_words, "\n");
			}
		s_count++;
		std::fflush(s_words);
		std::fflush(s_bytes);
	}
} // namespace DrawProbe
