// Shades plants and other decor by the fog of war at each corner, as the game shades the ground. Fork-local.

#include "AVPE/DecorFog.h"

#include "AVPE/GuestObjects.h"
#include "AVPE/NativePromptPlacement.h"
#include "GS/Renderers/Common/GSVertex.h"
#include "MTGS.h"
#include "vtlb.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace AVPE
{
	namespace
	{
		// Of a CRender node.
		constexpr u32 NodeLight = 0x18;
		// The node in a GDecor, and of a stub's node the stub, which points back at it (GDecorManager).
		constexpr u32 NodeInDecor = 0x70;
		constexpr u32 NodeStub = 0x6C;
		constexpr u32 StubLight = 0x18;
		constexpr u32 StubNode = 0x3C;
		// Of PS2ProcessVerts: 16 bytes of its stack that it never uses.
		constexpr u32 FreeStack = 0x114;
		// The way the model is mixed with what is there: 0 not at all, 1 by its opacity, 2 added. 0x80 is another flag.
		constexpr u32 StackBlend = 0x140;
		constexpr u32 BlendMask = 0x7F;
		// By that number VU1 takes the ALPHA register from the low half of y in a table that is sent with every frame. Rows 7 to 9 hold
		// GIF tags: there that half has BlendMark and 14 bits that say nothing, in which the port puts the same ways to mix.
		constexpr u32 BlendTable = Symbol::SpriteMeshDMA + 0x14;
		constexpr u32 BlendRow = 0x10;
		constexpr u32 FirstMarkedBlend = 7;
		constexpr std::array<u16, 3> MarkedBlends{DecorFog::BlendMark, DecorFog::BlendMark | 0x44, DecorFog::BlendMark | 0x48};
		constexpr u32 WorldWindow = 0;

		// GFOWManager.
		constexpr u32 FogLeft = 0x34;
		constexpr u32 FogRow = 0x3C;
		constexpr u32 FogPlaces = 0x48;
		constexpr u32 FogSeenNow = 0x68;
		constexpr u32 FogNeverSeen = 0x78;
		constexpr u32 FogSeenBefore = 0x88;
		constexpr s32 MostPlaces = 1024;

		template <typename T>
		bool Read(const u32 address, T* const value)
		{
			return GuestObjects::ReadBytes(address, value, sizeof(T));
		}

		std::optional<DecorFog::Fog> ReadFog()
		{
			DecorFog::Fog fog;
			u32 manager = 0;
			float now = 0.0f;
			std::array<float, 2> corner{};
			// The length of a row, then the size.
			std::array<s32, 3> size{};
			u32 places = 0;
			if (!Read(Symbol::pThe__11GFOWManager, &manager) || manager == 0 || !Read(Symbol::tGameTime__10CGameTimer, &now) ||
				!Read(manager + FogLeft, &corner) || !Read(manager + FogRow, &size) || !Read(manager + FogPlaces, &places) ||
				!Read(manager + FogSeenNow, &fog.seen_now) || !Read(manager + FogNeverSeen, &fog.never_seen) || !Read(manager + FogSeenBefore, &fog.seen_before))
			{
				return std::nullopt;
			}
			const auto [row, across, down] = size;
			if (across < 2 || down < 2 || across > row || row > MostPlaces || down > MostPlaces)
				return std::nullopt;
			fog.left = corner[0];
			fog.top = corner[1];
			fog.across = across;
			fog.down = down;
			fog.light.resize(static_cast<size_t>(across) * down);
			std::array<float, MostPlaces> until;
			for (s32 y = 0; y < down; y++)
			{
				if (!GuestObjects::ReadBytes(places + static_cast<u32>(y * row) * sizeof(float), until.data(), static_cast<u32>(across) * sizeof(float)))
					return std::nullopt;
				std::transform(until.begin(), until.begin() + across, fog.light.begin() + static_cast<size_t>(y) * across,
					[now](const float place) { return DecorFog::Fog::LightOf(place, now); });
			}
			return fog;
		}

		std::optional<std::array<float, 16>> Inverse(const std::array<float, 16>& matrix)
		{
			// Gauss and Jordan, with the largest number of a column first.
			std::array<std::array<double, 8>, 4> rows{};
			for (size_t row = 0; row < 4; row++)
			{
				for (size_t column = 0; column < 4; column++)
					rows[row][column] = matrix[row * 4 + column];
				rows[row][4 + row] = 1.0;
			}
			for (size_t column = 0; column < 4; column++)
			{
				const auto largest = std::max_element(rows.begin() + column, rows.end(),
					[column](const auto& one, const auto& other) { return std::abs(one[column]) < std::abs(other[column]); });
				std::swap(rows[column], *largest);
				const double by = rows[column][column];
				if (!(std::abs(by) > 1e-9) || !std::isfinite(by))
					return std::nullopt;
				for (double& number : rows[column])
					number /= by;
				for (size_t row = 0; row < 4; row++)
				{
					if (row == column)
						continue;
					const double times = rows[row][column];
					for (size_t place = 0; place < 8; place++)
						rows[row][place] -= times * rows[column][place];
				}
			}
			std::array<float, 16> inverse;
			for (size_t place = 0; place < 16; place++)
				inverse[place] = static_cast<float>(rows[place / 4][4 + place % 4]);
			return inverse;
		}
	} // namespace

	u8 DecorFog::Fog::LightOf(const float until, const float now)
	{
		// RenderMap's own number, by which 127 is all the light.
		constexpr float LightASecond = 65.5f / 127.0f;
		if (until < 0.0f)
			return 0;
		return static_cast<u8>(1.0f + 254.0f * std::clamp((until - now) * LightASecond, 0.0f, 1.0f));
	}

	DecorFog::Colour DecorFog::Fog::At(const float x, const float y) const
	{
		// What is no number is taken as 0.
		const float along = std::fmin(std::fmax(x - left, 0.0f), static_cast<float>(across - 1));
		const float along_down = std::fmin(std::fmax(y - top, 0.0f), static_cast<float>(down - 1));
		const s32 column = std::min(static_cast<s32>(along), across - 2);
		const s32 row = std::min(static_cast<s32>(along_down), down - 2);
		const float right = along - static_cast<float>(column);
		const float below = along_down - static_cast<float>(row);
		Colour colour{};
		const auto add = [&](const s32 corner_x, const s32 corner_y, const float share) {
			const u8 here = light[static_cast<size_t>(corner_y) * across + corner_x];
			const float now = here == 0 ? 0.0f : static_cast<float>(here - 1) / 254.0f;
			for (size_t part = 0; part < colour.size(); part++)
				colour[part] += share * (here == 0 ? never_seen[part] : std::lerp(seen_before[part], seen_now[part], now));
		};
		add(column, row, (1.0f - right) * (1.0f - below));
		add(column + 1, row, right * (1.0f - below));
		add(column, row + 1, (1.0f - right) * below);
		add(column + 1, row + 1, right * below);
		return colour;
	}

	std::optional<DecorFog::View> DecorFog::View::From(const std::array<float, 24>& slot)
	{
		std::array<float, 16> matrix;
		std::copy_n(slot.begin(), matrix.size(), matrix.begin());
		const std::optional<std::array<float, 16>> inverse = Inverse(matrix);
		const Point scale{slot[16], slot[17], slot[18]};
		if (!inverse || std::ranges::any_of(scale, [](const float part) { return !(std::abs(part) > 1.0f); }))
			return std::nullopt;
		return View{.to_world = *inverse, .scale = scale, .origin = {slot[20], slot[21], slot[22]}};
	}

	DecorFog::Point DecorFog::View::World(const float across, const float down, const float depth) const
	{
		const std::array<float, 4> clip{(across - origin[0]) / scale[0], (down - origin[1]) / scale[1], (depth - origin[2]) / scale[2], 1.0f};
		std::array<float, 4> world{};
		for (size_t row = 0; row < 4; row++)
		{
			for (size_t part = 0; part < 4; part++)
				world[part] += clip[row] * to_world[row * 4 + part];
		}
		return {world[0] / world[3], world[1] / world[3], world[2] / world[3]};
	}

	void DecorFog::BeginNode(const u32 node)
	{
		m_decor = false;
		u32 stub = 0;
		u32 light = 0;
		u32 back = 0;
		u32 type = 0;
		if (!m_on.load(std::memory_order_relaxed) || !Read(node + NodeLight, &light) || light == 0)
			return;
		m_decor = (Read(node - NodeInDecor, &type) && type == Symbol::__vt__6GDecor) ||
		          (Read(node + NodeStub, &stub) && stub != 0 && light == stub + StubLight && Read(stub + StubNode, &back) && back == node);
	}

	std::optional<u32> DecorFog::LightFor(const u32 stack, const u32 light)
	{
		u32 window = 0;
		std::array<float, 4> given{};
		u32 blend = 0;
		if (!m_decor || light == 0 || !Read(NativePromptPlacement::CurrentWindowAddress, &window) || window != WorldWindow ||
			!Read(light, &given) || given[3] != 1.0f || !Read(stack + StackBlend, &blend))
		{
			return std::nullopt;
		}
		if ((blend & BlendMask) >= MarkedBlends.size())
			return std::nullopt;
		blend += FirstMarkedBlend;
		constexpr std::array<float, 4> FullLight{1.0f, 1.0f, 1.0f, 1.0f};
		if (!vtlb_memSafeWriteBytes(stack + FreeStack, FullLight.data(), sizeof(FullLight)) || !vtlb_memSafeWriteBytes(stack + StackBlend, &blend, sizeof(blend)))
			return std::nullopt;
		m_any = true;
		return stack + FreeStack;
	}

	void DecorFog::EndFrame()
	{
		if (!std::exchange(m_any, false))
		{
			// No menu is shaded by the last mission's fog.
			if (std::exchange(m_shown, false))
				MTGS::RunOnGSThread([] { Process().m_frame.reset(); });
			return;
		}
		for (u32 blend = 0; blend < MarkedBlends.size(); blend++)
			vtlb_memSafeWriteBytes(BlendTable + (FirstMarkedBlend + blend) * BlendRow, &MarkedBlends[blend], sizeof(u16));
		std::array<float, 24> slot{};
		std::optional<Fog> fog = ReadFog();
		std::optional<View> view = Read(Symbol::ViewportData, &slot) ? View::From(slot) : std::nullopt;
		if (!fog || !view)
			return;
		m_shown = true;
		MTGS::RunOnGSThread([frame = Frame{std::move(*fog), *view}]() mutable { Process().Show(std::move(frame)); });
	}

	void DecorFog::Shade(const std::span<GSVertex> corners)
	{
		if (m_frame)
			Shade(corners, *m_frame);
	}

	void DecorFog::Shade(const std::span<GSVertex> corners, const Frame& frame)
	{
		for (GSVertex& corner : corners)
		{
			const Point world = frame.view.World(static_cast<float>(corner.XYZ.X) / 16.0f, static_cast<float>(corner.XYZ.Y) / 16.0f, static_cast<float>(corner.XYZ.Z));
			const Colour light = frame.fog.At(world[0], world[1]);
			const auto shaded = [](const u32 full, const float share) { return static_cast<u8>(std::clamp(static_cast<float>(full) * share + 0.5f, 0.0f, 255.0f)); };
			corner.RGBAQ.R = shaded(corner.RGBAQ.R, light[0]);
			corner.RGBAQ.G = shaded(corner.RGBAQ.G, light[1]);
			corner.RGBAQ.B = shaded(corner.RGBAQ.B, light[2]);
		}
	}

	DecorFog& DecorFog::Process()
	{
		static DecorFog s_process_decor_fog;
		return s_process_decor_fog;
	}
} // namespace AVPE
