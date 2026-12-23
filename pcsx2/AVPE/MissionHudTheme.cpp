// The PC mission HUD's colours and shapes for each faction. Fork-local.

#include "AVPE/MissionHudTheme.h"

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
			.panel = Colour(0x0A121A),
			.cell = Colour(0x142432),
			.empty = Colour(0x0D1720),
			.hot = Colour(0x284A62),
			.line = Colour(0x4A7896),
			.empty_line = Colour(0x223644),
			.lit = Colour(0x78D7FF),
			.text = Colour(0xCDE4F0),
			.dim = Colour(0x7896AA),
			.accent = Colour(0xFFBE46),
			.bad = Colour(0xFF6E5A),
			.price = Colour(0xFFD76E),
			.hint = Colour(0x080E14, 245),
		};

		constexpr MissionHudTheme Predators{
			.shape = MissionHudTheme::Shape::Blade,
			.panel = Colour(0x1A0C08),
			.cell = Colour(0x371A10),
			.empty = Colour(0x21100B),
			.hot = Colour(0x6B2C14),
			.line = Colour(0xA8683A),
			.empty_line = Colour(0x4A2A1A),
			.lit = Colour(0xFF9A4A),
			.text = Colour(0xF2DCC4),
			.dim = Colour(0xA88468),
			.accent = Colour(0xFF3C28),
			.bad = Colour(0xFF6450),
			.price = Colour(0xFFD070),
			.hint = Colour(0x140804, 245),
		};

		constexpr MissionHudTheme Aliens{
			.shape = MissionHudTheme::Shape::Bone,
			.panel = Colour(0x0B120D),
			.cell = Colour(0x1A2C1F),
			.empty = Colour(0x101A13),
			.hot = Colour(0x34603A),
			.line = Colour(0x5E8C62),
			.empty_line = Colour(0x28402C),
			.lit = Colour(0xA8F56E),
			.text = Colour(0xD6E8D2),
			.dim = Colour(0x829C84),
			.accent = Colour(0xE6F05A),
			.bad = Colour(0xFF7A5A),
			.price = Colour(0xE8E07A),
			.hint = Colour(0x080E09, 245),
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
} // namespace AVPE
