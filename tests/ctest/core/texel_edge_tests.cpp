// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

// The core mixes a texture's texels itself: it reads four of them, half a texel to each side, and weighs them by where the place lies
// between them. The graphics card picks each texel, the shader works out the weights, and at a texel's edge the two have to agree.
// One draw on a graphics card, with the texels picked by the card and by the shader's own sum; both have to be the same picture.
//
// AVPE_TEST_RENDERER=vulkan or metal. Writes texel-edges-*.png.

#include "WholeConsole.h"

#include "pcsx2/GS/Renderers/Common/GSDevice.h"
#include "pcsx2/GS/Renderers/Common/GSVertex.h"
#include "pcsx2/MTGS.h"

#include <fmt/format.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <vector>

namespace
{
	constexpr int Width = 1920, Height = 1344, TextureSize = 128;

	enum class Picks
	{
		Card, // four texels, mixed by the shader
		Shader, // the same, and the shader says which they are
		Filter // the card's own filter
	};

	GSTexture* Grain()
	{
		GSTexture* const texture = g_gs_device->CreateTexture(TextureSize, TextureSize, 1, GSTexture::Format::Color);
		std::vector<u32> texels(TextureSize * TextureSize);
		u32 noise = 1;
		for (u32& texel : texels)
		{
			noise = noise * 1664525u + 1013904223u;
			texel = 0x80000000u | (64 + (noise >> 25)) * 0x010101u;
		}
		texture->Update(GSVector4i(0, 0, TextureSize, TextureSize), texels.data(), TextureSize * 4);
		return texture;
	}

	// Ground that goes away from the eye, turned a little, so that every pixel lies elsewhere between the texels.
	std::vector<u8> Draw(GSTexture* const texture, const Picks picks, const float along, const char* const picture)
	{
		struct Place
		{
			float x, y, s, t, q;
		};
		static constexpr std::array<Place, 4> places{{{0, 0, 0.13f, 0.07f, 0.4f}, {640, 0, 3.41f, 0.59f, 0.4f}, {0, 448, 0.71f, 1.83f, 1.0f}, {640, 448, 1.97f, 2.11f, 1.0f}}};
		static constexpr std::array<u16, 6> order{0, 1, 2, 1, 2, 3};
		alignas(32) std::array<GSVertex, 4> corners{};
		for (size_t i = 0; i < places.size(); i++)
		{
			corners[i].XYZ.X = static_cast<u16>(places[i].x * 16.0f);
			corners[i].XYZ.Y = static_cast<u16>(places[i].y * 16.0f);
			corners[i].RGBAQ.Q = places[i].q;
			corners[i].ST.S = (places[i].s + along) * places[i].q;
			corners[i].ST.T = (places[i].t + along) * places[i].q;
			corners[i].RGBAQ.U32[0] = 0x80808080;
		}

		GSTexture* const target = g_gs_device->CreateRenderTarget(Width, Height, GSTexture::Format::Color);
		g_gs_device->ClearRenderTarget(target, 0xFF000000);
		static GSHWDrawConfig config;
		std::memset(static_cast<void*>(&config), 0, sizeof(config));
		config.rt = target;
		config.tex = texture;
		config.verts = corners.data();
		config.indices = order.data();
		config.nverts = 4;
		config.nindices = 6;
		config.indices_per_prim = 3;
		config.scissor = config.drawarea = GSVector4i(0, 0, Width, Height);
		config.topology = GSHWDrawConfig::Topology::Triangle;
		config.vs.tme = config.vs.iip = 1;
		config.ps.iip = config.ps.tcc = config.ps.no_color1 = 1;
		config.ps.ltf = picks != Picks::Filter;
		config.sampler.biln = picks == Picks::Filter;
		config.ps.region_rect = picks == Picks::Shader;
		config.sampler.tau = config.sampler.tav = 1;
		config.colormask.wrgba = 0xF;
		config.depth.ztst = ZTST_ALWAYS;
		config.cb_vs.vertex_scale = {2.0f / (640 * 16), 2.0f / (448 * 16)};
		config.cb_vs.vertex_offset = {1.0f, 1.0f};
		config.cb_vs.texture_scale = {1.0f, 1.0f};
		config.cb_vs.max_depth = 0xFFFFFFFF;
		config.cb_ps.WH = GSVector4(TextureSize, TextureSize, TextureSize, TextureSize);
		config.cb_ps.HalfTexel = GSVector4(-0.5f, -0.5f, 0.5f, 0.5f) / config.cb_ps.WH.zwzw();
		config.cb_ps.STRange = GSVector4(0, 0, TextureSize - 1, TextureSize - 1);
		config.cb_ps.STScale = {1.0f, 1.0f};
		config.cb_ps.ScaleFactor = GSVector4(3.0f, 1.0f / 3.0f, 3.0f, 1.0f);
		g_gs_device->RenderHW(config);

		std::vector<u8> grey(Width * Height);
		const GSVector4i all(0, 0, Width, Height);
		const std::unique_ptr<GSDownloadTexture> copy = g_gs_device->CreateDownloadTexture(Width, Height, GSTexture::Format::Color);
		copy->CopyFromTexture(all, target, all, 0);
		copy->Flush();
		if (copy->Map(all))
		{
			for (int y = 0; y < Height; y++)
				for (int x = 0; x < Width; x++)
					grey[y * Width + x] = copy->GetMapPointer()[y * copy->GetMapPitch() + x * 4];
			copy->Unmap();
		}
		if (picture)
			EXPECT_TRUE(target->Save(picture));
		g_gs_device->Recycle(target);
		return grey;
	}

	void Compare()
	{
		GSTexture* const texture = Grain();
		// The game's ground repeats its texture, so its coordinates grow with the way from the corner of the map.
		for (const float along : {0.0f, 16.0f, 100.0f})
		{
			const std::vector<u8> shader = Draw(texture, Picks::Shader, along, nullptr);
			EXPECT_GT(*std::max_element(shader.begin(), shader.end()), 100) << "nothing was drawn";
			for (const auto& [picks, name] : {std::pair{Picks::Card, "card"}, std::pair{Picks::Filter, "filter"}})
			{
				const std::string picture = std::filesystem::absolute(fmt::format("texel-edges-{}-{}.png", name, along)).string();
				const std::vector<u8> drawn = Draw(texture, picks, along, picture.c_str());
				int wrong = 0, furthest = 0;
				for (size_t i = 0; i < drawn.size(); i++)
				{
					const int off = std::abs(drawn[i] - shader[i]);
					wrong += off > 6;
					furthest = std::max(furthest, off);
				}
				std::printf("texel edges, %s, from %g: %d of %zu pixels are another texel's, the furthest off by %d\n", name, along, wrong, drawn.size(), furthest);
				EXPECT_EQ(wrong, 0);
			}
		}
		g_gs_device->Recycle(texture);
	}
} // namespace

TEST(TexelEdges, TheCardAndTheShaderPickTheSameTexels)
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
