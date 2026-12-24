// The PC mission HUD's colours and shapes for each faction. Fork-local.

#include "AVPE/MissionHudTheme.h"

#include <cmath>

namespace AVPE
{
	namespace
	{
		constexpr ImU32 Colour(const u32 rgb, const u8 alpha = 255)
		{
			return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, alpha);
		}

		constexpr MissionHudTheme Marines{
			.shape = MissionHudTheme::Shape::Plate,
			.folder = "marines",
			.left_foot = 170.0f,
			.right_foot = 14.0f,
			.cap = {{{0.0f, 0.0f}, {20.0f, 18.0f}, {20.0f, 18.0f}, {20.0f, 18.0f}}},
			.ridge = 0.0f,
			.ground = Colour(0x416C7F),
			.panel = Colour(0x0A121A),
			.cell = Colour(0x142432),
			.hot = Colour(0x284A62),
			.line = Colour(0x4A7896),
			.lit = Colour(0x78D7FF),
			.text = Colour(0xCDE4F0),
			.dim = Colour(0x7896AA),
			.accent = Colour(0xFFBE46),
			.bad = Colour(0xFF6E5A),
			.price = Colour(0xFFD76E),
			.menu_ground = Colour(0x124087),
			.menu_rim = Colour(0x4AD4DE),
		};

		constexpr MissionHudTheme Predators{
			.shape = MissionHudTheme::Shape::Blade,
			.folder = "predators",
			.left_foot = 178.0f,
			.right_foot = 16.0f,
			.cap = {{{0.0f, 0.0f}, {22.0f, 11.0f}, {32.0f, 28.0f}, {60.0f, 21.0f}}},
			.ridge = 5.0f,
			.ground = Colour(0x7F4824),
			.panel = Colour(0x1A0C08),
			.cell = Colour(0x371A10),
			.hot = Colour(0x6B2C14),
			.line = Colour(0xA8683A),
			.lit = Colour(0xFF9A4A),
			.text = Colour(0xF2DCC4),
			.dim = Colour(0xA88468),
			.accent = Colour(0xFF3C28),
			.bad = Colour(0xFF6450),
			.price = Colour(0xFFD070),
			.menu_ground = Colour(0xA31C1C),
			.menu_rim = Colour(0xD97A36),
		};

		constexpr MissionHudTheme Aliens{
			.shape = MissionHudTheme::Shape::Bone,
			.folder = "aliens",
			.left_foot = 176.0f,
			.right_foot = 12.0f,
			.cap = {{{0.0f, 0.0f}, {10.0f, 6.0f}, {27.0f, 14.0f}, {64.0f, 22.0f}}},
			.ridge = 9.0f,
			.ground = Colour(0x667F4C),
			.panel = Colour(0x0B120D),
			.cell = Colour(0x1A2C1F),
			.hot = Colour(0x34603A),
			.line = Colour(0x5E8C62),
			.lit = Colour(0xA8F56E),
			.text = Colour(0xD6E8D2),
			.dim = Colour(0x829C84),
			.accent = Colour(0xE6F05A),
			.bad = Colour(0xFF7A5A),
			.price = Colour(0xE8E07A),
			.menu_ground = Colour(0x2E6B1C),
			.menu_rim = Colour(0x8FD94A),
		};
	} // namespace

	const MissionHudTheme& MissionHudTheme::Of(const HudFaction faction)
	{
		switch (faction)
		{
			case HudFaction::Predators:
				return Predators;
			case HudFaction::Aliens:
				return Aliens;
			case HudFaction::Marines:
				break;
		}
		return Marines;
	}

	float MissionHudTheme::CapRise(const float out) const
	{
		if (out <= cap.front().out)
			return 0.0f;
		for (size_t point = 1; point < cap.size(); point++)
		{
			const CapPoint& last = cap[point - 1];
			const CapPoint& next = cap[point];
			if (out < next.out)
				return std::lerp(last.rise, next.rise, (out - last.out) / (next.out - last.out));
		}
		return cap.back().rise;
	}
} // namespace AVPE
