// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

// The game draws its ground in layers, one sheet of triangles on another, all with the same depth, which the shader rounds down to the
// GS's whole numbers. An upper layer is mixed with the one below it and must cover each pixel of it. Apple's chips give the shader a
// depth that can be a rounding step above the one they test. Where a shader promises to only lower the depth, they reject a mixed
// pixel by their own depth before it runs, and that lies below what the lowest layer wrote: there the shader promises nothing
// (GSDevice's rounded_depth_above). Two sheets on a graphics card, as the core has them drawn.
//
// AVPE_TEST_RENDERER=vulkan or metal. Writes ground-layers.png.

#include "WholeConsole.h"

#include "pcsx2/GS/Renderers/Common/GSDevice.h"
#include "pcsx2/GS/Renderers/Common/GSVertex.h"
#include "pcsx2/MTGS.h"

#include <gtest/gtest.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>

namespace
{
	constexpr int Width = 1920, Height = 1344;
	constexpr u32 Below = 0x80000040, Above = 0x80004000; // red, green

	void DrawSheet(GSTexture* const colour, GSTexture* const depth, const u32 far, const u32 near, const bool lowest)
	{
		alignas(32) std::array<GSVertex, 4> corners{};
		static constexpr std::array<u16, 6> order{0, 1, 2, 1, 2, 3};
		for (u32 i = 0; i < 4; i++)
		{
			corners[i].XYZ.X = i % 2 * 640 * 16;
			corners[i].XYZ.Y = i / 2 * 448 * 16;
			corners[i].XYZ.Z = (i / 2 ? near : far) + i % 2 * (near - far) / 7;
			corners[i].RGBAQ.Q = 1.0f;
			corners[i].RGBAQ.U32[0] = lowest ? Below : Above;
		}
		static GSHWDrawConfig config;
		std::memset(static_cast<void*>(&config), 0, sizeof(config));
		config.rt = colour;
		config.ds = depth;
		config.verts = corners.data();
		config.indices = order.data();
		config.nverts = 4;
		config.nindices = 6;
		config.indices_per_prim = 3;
		config.scissor = config.drawarea = GSVector4i(0, 0, Width, Height);
		config.topology = GSHWDrawConfig::Topology::Triangle;
		config.vs.iip = config.ps.iip = config.ps.no_color1 = 1;
		config.ps.tfx = 4;
		config.ps.zfloor = 1;
		config.colormask.wrgba = 0xF;
		config.depth.ztst = ZTST_GEQUAL;
		config.depth.zwe = 1;
		if (!lowest)
		{
			config.blend = GSHWDrawConfig::BlendState(true, GSDevice::SRC1_ALPHA, GSDevice::INV_SRC1_ALPHA, GSDevice::OP_ADD, GSDevice::CONST_ONE,
				GSDevice::CONST_ZERO, false, 0);
			config.ps.no_color1 = 0;
		}
		config.cb_vs.vertex_scale = {2.0f / (640 * 16), 2.0f / (448 * 16)};
		config.cb_vs.vertex_offset = {1.0f, 1.0f};
		config.cb_vs.max_depth = 0xFFFFFFFF;
		config.cb_ps.ScaleFactor = GSVector4(3.0f, 1.0f / 3.0f, 3.0f, 1.0f);
		g_gs_device->RenderHW(config);
	}

	int Missing(const u32 far, const u32 near, const char* const picture)
	{
		GSTexture* const colour = g_gs_device->CreateRenderTarget(Width, Height, GSTexture::Format::Color);
		GSTexture* const depth = g_gs_device->CreateDepthStencil(Width, Height);
		g_gs_device->ClearRenderTarget(colour, 0xFF000000);
		g_gs_device->ClearDepth(depth, 0.0f);
		DrawSheet(colour, depth, far, near, true);
		DrawSheet(colour, depth, far, near, false);

		int missing = 0;
		const GSVector4i all(0, 0, Width, Height);
		const std::unique_ptr<GSDownloadTexture> copy = g_gs_device->CreateDownloadTexture(Width, Height, GSTexture::Format::Color);
		copy->CopyFromTexture(all, colour, all, 0);
		copy->Flush();
		if (copy->Map(all))
		{
			for (int y = 0; y < Height; y++)
				for (int x = 0; x < Width; x++)
					missing += copy->GetMapPointer()[y * copy->GetMapPitch() + x * 4 + 1] == 0;
			copy->Unmap();
		}
		else
			ADD_FAILURE() << "no picture";
		if (picture)
			EXPECT_TRUE(colour->Save(picture));
		g_gs_device->Recycle(colour);
		g_gs_device->Recycle(depth);
		return missing;
	}

	void Compare()
	{
		const std::string picture = std::filesystem::absolute("ground-layers.png").string();
		for (const u32 far : {20'000u, 300'000u, 3'000'000u, 8'500'000u, 12'000'000u, 1'000'000'000u})
		{
			const u32 near = far + far / 4;
			const int missing = Missing(far, near, far == 300'000u ? picture.c_str() : nullptr);
			std::printf("ground layers, depth %u to %u: %d pixels of the upper one missing\n", far, near, missing);
			EXPECT_EQ(missing, 0);
		}
	}
} // namespace

TEST(GroundLayers, NoPixelOfTheUpperIsMissing)
{
	if (!WholeConsole::Resources() || !std::getenv("AVPE_TEST_RENDERER"))
		GTEST_SKIP() << "AVPE_TEST_RESOURCES and AVPE_TEST_RENDERER say what to draw with";
	WholeConsole::Run run;
	run.folder = std::filesystem::absolute("console");
	run.on_graphics_card = true;
	run.on_frame = [](const u32 frame) {
		if (frame == 10)
		{
			MTGS::RunOnGSThread(&Compare);
			MTGS::WaitGS(false);
		}
		return frame < 10;
	};
	ASSERT_EQ(WholeConsole::Play(run), "");
}
