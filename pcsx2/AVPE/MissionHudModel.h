// What the PC mission HUD shows, read from AVP:E's own objects. Fork-local.

#pragma once

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeInputCallbacks.h"
#include "AVPE/PresentedDisplay.h"

#include <array>
#include <optional>
#include <string>
#include <unordered_set>
#include <vector>

namespace AVPE
{
	enum class HudFaction : u8
	{
		Marines,
		Predators,
		Aliens,
	};

	// What a unit has besides its health: a Predator's or Shrine's energy, the credits left in an Atmo.
	struct MissionHudReserve
	{
		const char* label = "";
		float amount = 0.0f;
		float most = 0.0f;
	};

	struct MissionHudUnit
	{
		u32 object = 0;
		u32 handle = 0;
		u32 vtable = 0;
		float health = 0.0f;
		float max_health = 0.0f;
		// GUnit::AttitudeSettingEnum.
		u32 stance = 0;
		// Its CRendStaticSkeleton, another one after an upgrade.
		u32 model = 0;
		// Its GUnitMover; 0 for what stays where it is, such as an egg, a sentry gun or a machine that is set up.
		u32 mover = 0;
		// The weapon it fights with; 0 when it has none.
		u32 weapon = 0;
	};

	// One of the human player's entries in the guest's tech tree: a kind of unit or a vision mode.
	struct MissionHudTech
	{
		// The CRC of its name.
		u32 id = 0;
		bool enabled = false;
		bool upgradable = false;
		bool upgraded = false;

		bool operator==(const MissionHudTech&) const = default;
	};

	struct MissionHudModel
	{
		static inline constexpr u32 HudInstance = Symbol::pThe__11GInGameMenu;
		static inline constexpr u32 CurrentMenuOffset = 0x27C;
		// Of a menu item.
		static inline constexpr u32 FirstChildOffset = 0x08;
		static inline constexpr u32 NextSiblingOffset = 0x10;
		static inline constexpr u32 PointerInstance = Symbol::pThe__11GAvPPointer;
		static inline constexpr u32 SelectionOffset = 0x1B0;
		// CRender nodes of the guest's round cursor, a flat sprite, and of its selection disk.
		static inline constexpr u32 PointerSpriteNode = 0x70;
		static inline constexpr u32 PointerDiskNode = 0x10C;
		static inline constexpr u32 MarkObjectOffset = 0xA8;
		static inline constexpr u32 ObjectHandleOffset = 0x18;
		// GPhysical::GetHealth and the maximum GStatHealthDisplay::Update divides by.
		static inline constexpr u32 HealthOffset = 0xFC;
		static inline constexpr u32 MaxHealthOffset = 0x100;
		static inline constexpr u32 StanceOffset = 0x468;
		static inline constexpr u32 MoverOffset = 0x3C;
		static inline constexpr u32 WeaponOffset = 0x4FC;
		// GAvPObject::GetName, and GAdultAlien's own for one a cyst has enhanced.
		static inline constexpr u32 NameOffset = 0x300;
		static inline constexpr u32 EnhancedVirtual = 0x1D0;
		static inline constexpr u32 EnhancedOffset = 0x54C;
		static inline constexpr u32 EnhancedNameOffset = 0xD5C;
		// What GStatEnergyDisplay, GStatSkullKeeperEnergyDisplay and GStatGoldDisplay show: the amount, then the most.
		// Every GPredator has the virtual.
		static inline constexpr u32 RechargeVirtual = 0x288;
		static inline constexpr std::array<u32, 2> PredatorEnergyOffsets{0xD34, 0xD30};
		static inline constexpr std::array<u32, 2> ShrineEnergyOffsets{0xD5C, 0xD58};
		static inline constexpr std::array<u32, 2> AtmoCreditsOffsets{0xD68, 0xD6C};
		static inline constexpr u32 WorldInstance = Symbol::pThe__9GAvPWorld;
		// GAvPWorld's GPlayerManager of the human player.
		static inline constexpr u32 PlayerOffset = 0x78;
		static inline constexpr u32 SpeciesOffset = 0x114;
		static inline constexpr u32 SupplyUnderwayOffset = 0xEC;
		static inline constexpr u32 DropshipUnderwayOffset = 0xF0;
		static inline constexpr u32 DropshipStartOffset = 0xF4;
		static inline constexpr u32 CreditsOffset = 0x190;
		// Four ZArrays of handles.
		static inline constexpr u32 GroupsOffset = 0x2E4;
		static inline constexpr u32 GroupStride = 0x10;
		// A ZArray of the handles of the units that can call for more: Comm Techs, shrines or Queens.
		static inline constexpr u32 BasesOffset = 0x3C0;
		static inline constexpr u32 UnitCountOffset = 0x508;
		static inline constexpr u32 UnitCapOffset = 0x50C;
		static inline constexpr u32 DropshipDurationOffset = 0x24C;
		static inline constexpr u32 GameTimeAddress = Symbol::tGameTime__10CGameTimer;
		static inline constexpr u32 PausedAddress = Symbol::bPaused__10CGameTimer;
		static inline constexpr u32 ItemNameOffset = 0x1C;
		static inline constexpr u32 MaxUnits = 64;
		static inline constexpr u32 MaxItems = 256;
		static inline constexpr u32 TechTreeInstance = Symbol::pThe__10GxTechTree;
		static inline constexpr u32 TechEntriesOffset = 0x38;
		static inline constexpr u32 TechEntrySize = 8;
		static inline constexpr u32 MaxTechEntries = 128;

		// A mission is on and the player may give orders.
		bool shown = false;
		HudFaction faction = HudFaction::Marines;
		std::vector<MissionHudUnit> units;
		// The game's own name of the first selected unit.
		std::string lead_name;
		std::optional<MissionHudReserve> lead_reserve;
		// The unit menu's item for the selected unit's special order; 0 when it has none.
		u32 special_item = 0;
		// The CRC of its name, which tells the orders apart.
		u32 special_name = 0;
		// In credits, for the plain order and the one with L1 held.
		u32 special_cost = 0;
		u32 shifted_special_cost = 0;
		float credits = 0.0f;
		u32 unit_count = 0;
		u32 unit_cap = 0;
		// Seconds until the dropship lands; negative when none is under way.
		float dropship_seconds = -1.0f;
		bool dropship_underway = false;
		u32 supply_underway = 0;
		// The unit that would call the dropship, a selected one first; 0 when there is none.
		u32 base = 0;
		std::vector<MissionHudTech> techs;
		// The handles of the units in each of the player's groups. The guest takes the dead out every frame.
		std::array<std::vector<u32>, 4> groups;
		// Where the guest draws the minimap, normalized to the picture; empty when unknown.
		DisplayRect map;
		// What an order would go to is an enemy.
		bool on_enemy = false;
		// The selection being dragged, normalized to the picture.
		std::optional<DisplayRect> drag;
		// The corner of it where the button went down.
		std::optional<NormalizedPoint> drag_from;
		// The CRender nodes of the original HUD's pictures and labels, which the PC HUD replaces.
		std::unordered_set<u32> replaced_nodes;

		// The groups this unit is in, in order.
		std::vector<u32> GroupsOf(u32 handle) const;
		// Whether the group and nothing else is selected.
		bool IsSelected(u32 group) const;

		static std::vector<u32> ReadGroup(const NativeInputCallbacks::Access& read, u32 player, u32 group);
		// The text at this address, up to its end or this many letters.
		static std::string ReadText(const NativeInputCallbacks::Access& read, u32 address, u32 max_length = 40);
		static std::string ReadUnitName(const NativeInputCallbacks::Access& read, u32 object);
		static std::optional<MissionHudReserve> ReadReserve(const NativeInputCallbacks::Access& read, u32 object);
		// The player's, also while the game is paused.
		static HudFaction ReadFaction(const NativeInputCallbacks::Access& read);
		static MissionHudModel Read(const NativeInputCallbacks::Access& read);

		// CCRC32::GetCRC: CRC-32 without the final inversion.
		static constexpr u32 NameCrc(const char* name)
		{
			u32 crc = 0xFFFFFFFF;
			for (; *name != 0; name++)
			{
				crc ^= static_cast<u8>(*name);
				for (int bit = 0; bit < 8; bit++)
					crc = (crc >> 1) ^ ((crc & 1) != 0 ? 0xEDB88320 : 0);
			}
			return crc;
		}
	};
} // namespace AVPE
