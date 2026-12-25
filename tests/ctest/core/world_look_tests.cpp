// SPDX-FileCopyrightText: 2026 AVPE contributors
// SPDX-License-Identifier: GPL-3.0+

// Light, shade, shadows, relief, glow and soft mist on a made-up piece of world, drawn by the graphics card with the program's own
// shaders. For computers that may not have the game, and to hold one graphics system's picture and time against another's.
//
// AVPE_TEST_RENDERER=vulkan or metal, AVPE_TEST_LOOK=0 for the same without the looks. Writes world-look.png.

// The looks are on the port's main branch; without them there is nothing to draw.
#if __has_include("pcsx2/AVPE/WorldLight.h")

#include "WholeConsole.h"

#include "pcsx2/AVPE/WorldLight.h"
#include "pcsx2/GS/Renderers/Common/GSDevice.h"
#include "pcsx2/GS/Renderers/Common/GSVertex.h"
#include "pcsx2/MTGS.h"

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string_view>
#include <vector>

namespace
{
	using Place = std::array<float, 3>;
	constexpr int Scale = 3;
	constexpr int Width = 640 * Scale, Height = 448 * Scale;
	constexpr int TextureSize = 256;

	// As WorldCamera has it where there is no game, 20 above the ground. A place is across, up and towards the camera.
	GSVertex Corner(const Place& world, const float s, const float t, const u32 colour)
	{
		const float up = world[1] - 20.0f, along = world[2] + 9.0f;
		const float away = -0.781f * up - 0.625f * along;
		const float across = world[0], high = 0.625f * up - 0.781f * along;
		GSVertex vertex{};
		vertex.RGBAQ.Q = 1.0f / away;
		vertex.ST.S = s / away;
		vertex.ST.T = t / away;
		vertex.RGBAQ.U32[0] = colour;
		vertex.XYZ.X = static_cast<u16>((320.0f + 320.0f * 2.93f * across / away) * 16.0f);
		vertex.XYZ.Y = static_cast<u16>((216.0f - 224.0f * 5.208f * high / away) * 16.0f);
		vertex.XYZ.Z = static_cast<u32>(4294967296.0 * 0.9 / away);
		return vertex;
	}

	struct Sheet
	{
		std::array<Place, 4> corners; // left and right above, left and right below
		float repeats;
		u32 colour;
		enum : u8
		{
			Solid,
			Mist,
			Flame
		} kind;
	};

	std::vector<Sheet> World()
	{
		std::vector<Sheet> all{{{{{-13, 0, -36}, {13, 0, -36}, {-7.5f, 0, -14}, {7.5f, 0, -14}}}, 6.0f, 0x80606060, Sheet::Solid}};
		for (const float x : {-6.0f, -1.5f, 3.0f})
		{
			const float r = x + 2.5f, z = -24.0f + x * 0.4f, b = z - 2.5f;
			all.push_back({{{{x, 3, z}, {r, 3, z}, {x, 0, z}, {r, 0, z}}}, 1.0f, 0x80507080, Sheet::Solid});
			all.push_back({{{{x, 3, b}, {r, 3, b}, {x, 3, z}, {r, 3, z}}}, 1.0f, 0x80708090, Sheet::Solid});
		}
		all.push_back({{{{-7, 4, -25.5f}, {7, 4, -25.5f}, {-7, -1, -22}, {7, -1, -22}}}, 1.0f, 0x1860A060, Sheet::Mist});
		all.push_back({{{{1.2f, 2.5f, -20}, {2.7f, 2.5f, -20}, {1.2f, 0, -20}, {2.7f, 0, -20}}}, 1.0f, 0x8020A0FF, Sheet::Flame});
		return all;
	}

	GSTexture* Pattern()
	{
		GSTexture* const texture = g_gs_device->CreateTexture(TextureSize, TextureSize, 9, GSTexture::Format::Color);
		std::vector<u32> level(TextureSize * TextureSize);
		for (int y = 0; y < TextureSize; y++)
			for (int x = 0; x < TextureSize; x++)
			{
				const bool groove = x % 64 < 6 || y % 64 < 6;
				const u32 grain = (x * 73856093u ^ y * 19349663u) >> 7 & 31;
				const u32 grey = groove ? 40 : 120 + grain;
				level[y * TextureSize + x] = 0x80000000u | grey << 16 | grey << 8 | grey;
			}
		for (int i = 0, size = TextureSize; size > 0; i++, size /= 2)
		{
			texture->Update(GSVector4i(0, 0, size, size), level.data(), size * 4, i);
			for (int y = 0; y < size / 2; y++)
				for (int x = 0; x < size / 2; x++)
				{
					u32 sum = 0;
					for (const int at : {0, 1, size, size + 1})
						sum += level[2 * y * size + 2 * x + at] & 0xFF;
					level[y * (size / 2) + x] = 0x80000000u | sum / 4 * 0x010101u;
				}
		}
		return texture;
	}

	void DrawSheet(const Sheet& sheet, GSTexture* const colour, GSTexture* const depth, GSTexture* const texture, const bool look)
	{
		using AVPE::WorldLight;
		alignas(32) std::array<GSVertex, 4> corners;
		for (u32 i = 0; i < 4; i++)
			corners[i] = Corner(sheet.corners[i], i % 2 * sheet.repeats, i / 2 * sheet.repeats, sheet.colour);
		static constexpr std::array<u16, 6> order{0, 1, 2, 1, 2, 3};

		static GSHWDrawConfig config;
		std::memset(static_cast<void*>(&config), 0, sizeof(config));
		config.rt = colour;
		config.ds = depth;
		config.tex = texture;
		config.verts = corners.data();
		config.indices = order.data();
		config.nverts = 4;
		config.nindices = 6;
		config.indices_per_prim = 3;
		config.scissor = config.drawarea = GSVector4i(0, 0, Width, Height);
		config.topology = GSHWDrawConfig::Topology::Triangle;
		config.vs.tme = 1;
		config.vs.iip = 1;
		config.ps.iip = 1;
		config.ps.tcc = 1;
		config.sampler.tau = config.sampler.tav = config.sampler.biln = 1;
		config.sampler.triln = static_cast<u8>(GS_MIN_FILTER::Linear_Mipmap_Linear);
		config.ps.automatic_lod = 1;
		config.colormask.wrgba = 0xF;
		config.depth.ztst = ZTST_GEQUAL;
		config.depth.zwe = sheet.kind == Sheet::Solid;
		config.ps.no_color1 = sheet.kind == Sheet::Solid;
		if (sheet.kind == Sheet::Mist)
			config.blend = {true, GSDevice::SRC1_ALPHA, GSDevice::INV_SRC1_ALPHA, GSDevice::OP_ADD, GSDevice::CONST_ONE, GSDevice::CONST_ZERO, false, 0};
		else if (sheet.kind == Sheet::Flame)
			config.blend = {true, GSDevice::SRC1_ALPHA, GSDevice::CONST_ONE, GSDevice::OP_ADD, GSDevice::CONST_ONE, GSDevice::CONST_ZERO, false, 0};
		config.cb_vs.vertex_scale = {2.0f / (640 * 16), 2.0f / (448 * 16)};
		config.cb_vs.vertex_offset = {1.0f, 1.0f};
		config.cb_vs.texture_scale = {1.0f, 1.0f};
		config.cb_vs.max_depth = 0xFFFFFFFF;
		config.cb_ps.WH = GSVector4(TextureSize, TextureSize, TextureSize, TextureSize);
		config.cb_ps.STScale = {1.0f, 1.0f};
		config.cb_ps.ScaleFactor = GSVector4(static_cast<float>(Scale), 1.0f / Scale, static_cast<float>(Scale), 1.0f);

		if (look)
		{
			WorldLight& light = WorldLight::Process();
			const WorldLight::Draw draw{.world = true, .writes_depth = sheet.kind == Sheet::Solid, .scale = Scale, .colour = colour, .depth = depth};
			light.Before(draw);
			std::vector<WorldLight::Corner> seen;
			seen.reserve(corners.size());
			for (const GSVertex& corner : corners)
				seen.push_back({std::ldexp(static_cast<float>(corner.XYZ.Z), -32), corner.RGBAQ.Q});
			light.See(seen);
			const WorldLight::Shading shading = light.For(draw);
			config.cb_ps.WorldLight = GSVector4(shading.light[0], shading.light[1], shading.light[2], shading.relief);
			config.cb_ps.WorldMist = GSVector4(shading.mist, shading.up[0], shading.up[1], shading.up[2]);
			config.cb_ps.WorldFrame = GSVector4(shading.centre[0], shading.centre[1], 1.0f / shading.focal[0], 1.0f / shading.focal[1]);
			config.cb_ps.WorldLine = GSVector4(shading.line.offset, shading.line.factor, 0.0f, 0.0f);
			config.ps.world_relief = shading.relief > 0.0f && draw.writes_depth;
			if (!draw.writes_depth && light.Distance())
			{
				config.ps.world_mist = 1;
				config.world_distance = light.Distance();
			}
		}
		g_gs_device->RenderHW(config);
	}

	void DrawWorld(const bool look, const std::filesystem::path& picture)
	{
		AVPE::WorldLight& light = AVPE::WorldLight::Process();
		light.TurnOn(look, look);
		light.EndFrame();
		const auto begin = std::chrono::steady_clock::now();
		if (look)
			ASSERT_TRUE(g_gs_device->PrepareWorldPasses());
		GSTexture* const colour = g_gs_device->CreateRenderTarget(Width, Height, GSTexture::Format::Color);
		GSTexture* const depth = g_gs_device->CreateDepthStencil(Width, Height);
		GSTexture* const texture = Pattern();
		const std::vector<Sheet> world = World();
		const bool timed = g_gs_device->SetGPUTimingEnabled(true);
		const std::unique_ptr<GSDownloadTexture> finished = g_gs_device->CreateDownloadTexture(1, 1, GSTexture::Format::Color);
		// The first have the shaders compiled.
		constexpr int Early = 60, Frames = 300;
		auto start = begin;
		float busy = 0.0f;
		for (int frame = -Early; frame < Frames; frame++)
		{
			if (frame == 0)
			{
				start = std::chrono::steady_clock::now();
				busy = 0.0f;
			}
			g_gs_device->ClearRenderTarget(colour, 0xFF201810);
			g_gs_device->ClearDepth(depth, 0.0f);
			for (const Sheet& sheet : world)
				DrawSheet(sheet, colour, depth, texture, look);
			light.EndFrame();
			if ((frame + Early) % 10 == 9)
			{
				finished->CopyFromTexture(GSVector4i(0, 0, 1, 1), colour, GSVector4i(0, 0, 1, 1), 0);
				finished->Flush();
				busy += g_gs_device->GetAndResetAccumulatedGPUTime();
			}
		}
		using Milliseconds = std::chrono::duration<double, std::milli>;
		const double took = Milliseconds(std::chrono::steady_clock::now() - start).count();
		std::printf("world look %d: %.3f ms a frame, the graphics card %.3f%s; the first %d took %.0f ms\n", look, took / Frames, busy / Frames,
			timed ? "" : " (it has no clock)", Early, Milliseconds(start - begin).count());
		EXPECT_TRUE(colour->Save(picture.string()));
		for (GSTexture* const one : {colour, depth, texture})
			g_gs_device->Recycle(one);
	}
} // namespace

TEST(WorldLook, OnTheGraphicsCard)
{
	const char* const renderer = std::getenv("AVPE_TEST_RENDERER");
	if (!WholeConsole::Resources() || !renderer)
		GTEST_SKIP() << "AVPE_TEST_RESOURCES and AVPE_TEST_RENDERER say what to draw with";
	const char* const look = std::getenv("AVPE_TEST_LOOK");
	WholeConsole::Run run;
	run.folder = std::filesystem::absolute("console");
	run.on_graphics_card = true;
	run.on_frame = [&](const u32 frame) {
		if (frame == 60)
		{
			MTGS::RunOnGSThread([&] { DrawWorld(!look || std::string_view(look) != "0", std::filesystem::absolute("world-look.png")); });
			MTGS::WaitGS(false);
		}
		return frame < 60;
	};
	ASSERT_EQ(WholeConsole::Play(run), "");
	EXPECT_FALSE(WholeConsole::Said("VK: the passes"));
}

#endif
