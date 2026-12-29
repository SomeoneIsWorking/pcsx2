// What the PC mission HUD shows, read from AVP:E's own objects. Fork-local.

#include "AVPE/MissionHudModel.h"

#include "AVPE/MissionHudSpecials.h"
#include "AVPE/MissionIntro.h"
#include "AVPE/MissionPortraits.h"
#include "AVPE/NativeDrawnItems.h"
#include "AVPE/NativeMenuItems.h"
#include "AVPE/NativeDragSelect.h"
#include "AVPE/NativeMinimap.h"
#include "AVPE/NativePromptPlacement.h"
#include "AVPE/NativeUnitCommands.h"
#include "AVPE/NativeWideView.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace AVPE
{
	namespace
	{
		constexpr u32 AlienSpecies = 1;
		constexpr u32 PredatorSpecies = 4;

		using Access = NativeInputCallbacks::Access;

		bool ReadFloat(const Access& read, const u32 address, float* const value)
		{
			u32 bits = 0;
			if (!read.word(address, &bits))
				return false;
			*value = std::bit_cast<float>(bits);
			return std::isfinite(*value);
		}

		void ReadUnits(const Access& read, std::vector<MissionHudUnit>* const units)
		{
			u32 pointer = 0;
			u32 selection = 0;
			u32 data = 0;
			u32 count = 0;
			if (!read.word(MissionHudModel::PointerInstance, &pointer) || !read.is_object(pointer) ||
				!read.word(pointer + MissionHudModel::SelectionOffset, &selection) || selection == 0 ||
				!read.word(selection, &data) || !read.word(selection + 4, &count) || count > MissionHudModel::MaxUnits)
			{
				return;
			}
			for (u32 index = 0; index < count; index++)
			{
				u32 mark = 0;
				MissionHudUnit unit;
				if (read.word(data + index * sizeof(u32), &mark) && mark != 0 &&
					read.word(mark + MissionHudModel::MarkObjectOffset, &unit.object) && read.is_object(unit.object) &&
					read.word(unit.object, &unit.vtable) &&
					read.word(unit.object + MissionHudModel::ObjectHandleOffset, &unit.handle) &&
					ReadFloat(read, unit.object + MissionHudModel::HealthOffset, &unit.health) &&
					ReadFloat(read, unit.object + MissionHudModel::MaxHealthOffset, &unit.max_health) &&
					read.word(unit.object + MissionHudModel::StanceOffset, &unit.stance) &&
					read.word(unit.object + MissionPortraits::ModelOffset, &unit.model) &&
					read.word(unit.object + MissionHudModel::MoverOffset, &unit.mover) &&
					read.word(unit.object + MissionHudModel::WeaponOffset, &unit.weapon))
				{
					units->push_back(unit);
				}
			}
		}

		// Every item under the current menu, the menu itself included.
		void ReadItems(const Access& read, const u32 menu, MissionHudModel* const model)
		{
			std::vector<u32> pending{menu};
			for (u32 seen = 0; !pending.empty() && seen < MissionHudModel::MaxItems; seen++)
			{
				const u32 item = pending.back();
				pending.pop_back();
				u32 vtable = 0;
				u32 child = 0;
				u32 next = 0;
				if (!read.is_object(item) || !read.word(item, &vtable) || !read.word(item + MissionHudModel::FirstChildOffset, &child) ||
					!read.word(item + MissionHudModel::NextSiblingOffset, &next))
				{
					continue;
				}
				if (next != 0 && item != menu)
					pending.push_back(next);
				// The mission's messages stay the game's own.
				if (vtable == Symbol::__vt__21GScrollingTextDisplay)
					continue;
				if (child != 0)
					pending.push_back(child);
				for (const u32 node : {NativeDrawnItems::PictureNodeOffset, NativeDrawnItems::LabelNodeOffset})
					model->replaced_nodes.insert(item + node);
				u32 word = 0;
				if (read.word(item + NativeDrawnItems::FocusFramePointerOffset, &word) && word != 0)
					model->replaced_nodes.insert(word);

				word = 0;
				if (vtable == Symbol::__vt__20GDropShipTimerButton)
				{
					u32 world = 0;
					u32 player = 0;
					float start = 0.0f;
					float duration = 0.0f;
					float now = 0.0f;
					if (read.word(MissionHudModel::WorldInstance, &world) && read.word(world + MissionHudModel::PlayerOffset, &player) &&
						ReadFloat(read, player + MissionHudModel::DropshipStartOffset, &start) && start > 0.0f &&
						ReadFloat(read, item + MissionHudModel::DropshipDurationOffset, &duration) &&
						ReadFloat(read, MissionHudModel::GameTimeAddress, &now))
					{
						model->dropship_seconds = std::max(0.0f, start + duration - now);
					}
				}
				else if (read.word(item + NativeMenuItems::ItemHotkeyOffset, &word) && word == NativeUnitCommands::SpecialHotkey)
				{
					model->special_item = item;
					read.word(item + MissionHudModel::ItemNameOffset, &model->special_name);
				}
			}
		}

		// The Comm Tech, Predator shrine or Queen to order with and what the player may have.
		void ReadOffers(const Access& read, const u32 player, MissionHudModel* const model)
		{
			u32 bases = 0;
			u32 count = 0;
			if (!read.word(player + MissionHudModel::BasesOffset, &bases) || !read.word(player + MissionHudModel::BasesOffset + 4, &count))
				return;
			for (u32 index = 0; index < count && index < MissionHudModel::MaxUnits; index++)
			{
				u32 handle = 0;
				u32 object = 0;
				u32 vtable = 0;
				if (!read.word(bases + index * sizeof(u32), &handle) ||
					!read.handle(handle, &object) || !read.word(object, &vtable) ||
					(vtable != Symbol::__vt__15GMarineCommTech && vtable != Symbol::__vt__12GSkullKeeper && vtable != Symbol::__vt__6GQueen))
				{
					continue;
				}
				if (std::ranges::find(model->units, object, &MissionHudUnit::object) != model->units.end())
				{
					model->base = object;
					break;
				}
				if (model->base == 0)
					model->base = object;
			}
			u32 tree = 0;
			if (!read.word(MissionHudModel::TechTreeInstance, &tree) || !read.is_object(tree))
				return;
			for (u32 index = 0; index < MissionHudModel::MaxTechEntries; index++)
			{
				constexpr u32 HumanSide = 1;
				const u32 entry = tree + MissionHudModel::TechEntriesOffset + index * MissionHudModel::TechEntrySize;
				u32 name = 0;
				u32 state = 0;
				if (!read.word(entry, &name) || name == 0 || !read.word(entry + 4, &state))
					return;
				// Bytes: enabled, upgradable, upgraded, side.
				if ((state >> 24) == HumanSide)
					model->techs.push_back({.id = name, .enabled = (state & 0xFF) != 0, .upgradable = (state & 0xFF00) != 0, .upgraded = (state & 0xFF0000) != 0});
			}
		}

		void ReadPointer(const NativeInputCallbacks::Access& read, MissionHudModel* const model)
		{
			u32 pointer = 0;
			if (!read.word(MissionHudModel::PointerInstance, &pointer) || !read.is_object(pointer))
				return;
			model->replaced_nodes.insert(pointer + MissionHudModel::PointerSpriteNode);
			model->replaced_nodes.insert(pointer + MissionHudModel::PointerDiskNode);
			model->on_enemy = NativeUnitCommands::IsOnEnemy(read);
			u32 growing = 0;
			DisplayRect box;
			if (!read.word(pointer + NativeDragSelect::GrowingOffset, &growing) || (growing & 0xFF) == 0 ||
				!ReadFloat(read, pointer + NativeDragSelect::BoxMinOffset, &box.left) ||
				!ReadFloat(read, pointer + NativeDragSelect::BoxMinOffset + 4, &box.top) ||
				!ReadFloat(read, pointer + NativeDragSelect::BoxMaxOffset, &box.right) ||
				!ReadFloat(read, pointer + NativeDragSelect::BoxMaxOffset + 4, &box.bottom))
			{
				return;
			}
			constexpr u32 PointerWindow = 0;
			const NativePromptPlacement::DrawOffset offset =
				NativePromptPlacement::ReadDrawOffset(PointerWindow, NativeWideView::FrameWidth, NativeWideView::FrameHeight, GuestObjects::ReadBytes).value_or(NativePromptPlacement::DrawOffset{});
			model->drag = DisplayRect{(std::min(box.left, box.right) + offset.x) / NativeWideView::FrameWidth,
				(std::min(box.top, box.bottom) + offset.y) / NativeWideView::FrameHeight,
				(std::max(box.left, box.right) + offset.x) / NativeWideView::FrameWidth,
				(std::max(box.top, box.bottom) + offset.y) / NativeWideView::FrameHeight};
			if (const std::optional<NativeDragSelect::Point> from = NativeDragSelect::Process().From())
				model->drag_from = NormalizedPoint{(from->x + offset.x) / NativeWideView::FrameWidth, (from->y + offset.y) / NativeWideView::FrameHeight};
		}
	} // namespace

	std::string MissionHudModel::ReadText(const Access& read, const u32 address, const u32 max_length)
	{
		std::string text;
		for (u32 index = 0; read.is_address(address & ~3u) && index < max_length; index++)
		{
			u32 word = 0;
			if (!read.word((address + index) & ~3u, &word))
				break;
			const char character = static_cast<char>(word >> (((address + index) & 3) * 8));
			if (character == 0)
				break;
			text.push_back(character);
		}
		return text;
	}

	std::string MissionHudModel::ReadUnitName(const Access& read, const u32 object)
	{
		u32 vtable = 0;
		u32 enhanced = 0;
		u32 name = 0;
		float enhancement = 0.0f;
		const bool other_name = read.word(object, &vtable) && read.word(vtable + EnhancedVirtual, &enhanced) &&
		                        enhanced == Symbol::IsCysticallyEnhanced__11GAdultAlienFv &&
		                        ReadFloat(read, object + EnhancedOffset, &enhancement) && enhancement > 0.0f;
		return read.word(object + (other_name ? EnhancedNameOffset : NameOffset), &name) ? ReadText(read, name) : std::string();
	}

	std::optional<MissionHudReserve> MissionHudModel::ReadReserve(const Access& read, const u32 object)
	{
		u32 vtable = 0;
		u32 recharge = 0;
		if (!read.word(object, &vtable))
			return std::nullopt;
		const auto reserve = [&](const char* const label, const std::array<u32, 2>& offsets) -> std::optional<MissionHudReserve> {
			MissionHudReserve found{.label = label};
			if (!ReadFloat(read, object + offsets[0], &found.amount) || !ReadFloat(read, object + offsets[1], &found.most) || found.most <= 0.0f)
				return std::nullopt;
			return found;
		};
		if (vtable == Symbol::__vt__12GSkullKeeper)
			return reserve("Energy", ShrineEnergyOffsets);
		if (vtable == Symbol::__vt__15GAtmosProcessor)
			return reserve("Credits", AtmoCreditsOffsets);
		if (read.word(vtable + RechargeVirtual, &recharge) && recharge == Symbol::RechargeBattery__9GPredatorFf)
			return reserve("Energy", PredatorEnergyOffsets);
		return std::nullopt;
	}

	HudFaction MissionHudModel::ReadFaction(const NativeInputCallbacks::Access& read)
	{
		u32 world = 0;
		u32 player = 0;
		u32 species = 0;
		if (!read.word(WorldInstance, &world) || !read.is_object(world) || !read.word(world + PlayerOffset, &player) ||
			!read.is_object(player) || !read.word(player + SpeciesOffset, &species))
			return HudFaction::Marines;
		return species == AlienSpecies ? HudFaction::Aliens : species == PredatorSpecies ? HudFaction::Predators :
		                                                                                   HudFaction::Marines;
	}

	std::vector<u32> MissionHudModel::GroupsOf(const u32 handle) const
	{
		std::vector<u32> found;
		for (u32 group = 0; group < groups.size(); group++)
		{
			if (std::ranges::find(groups[group], handle) != groups[group].end())
				found.push_back(group);
		}
		return found;
	}

	bool MissionHudModel::IsSelected(const u32 group) const
	{
		return !units.empty() && units.size() == groups[group].size() &&
		       std::ranges::is_permutation(units, groups[group], {}, &MissionHudUnit::handle);
	}

	std::vector<u32> MissionHudModel::ReadGroup(const Access& read, const u32 player, const u32 group)
	{
		const u32 array = player + GroupsOffset + group * GroupStride;
		u32 data = 0;
		u32 count = 0;
		std::vector<u32> members;
		if (!read.word(array, &data) || !read.word(array + 4, &count) || count > MaxUnits)
			return members;
		for (u32 index = 0; index < count; index++)
		{
			u32 handle = 0;
			if (read.word(data + index * sizeof(u32), &handle))
				members.push_back(handle);
		}
		return members;
	}

	MissionHudModel MissionHudModel::Read(const NativeInputCallbacks::Access& read)
	{
		MissionHudModel model;
		u32 hud = 0;
		u32 menu = 0;
		u32 vtable = 0;
		u32 map_menu = 0;
		u32 paused = 0;
		u32 world = 0;
		u32 player = 0;
		// Stays 0 until the briefing is over.
		float time = 0.0f;
		if (!read.word(HudInstance, &hud) || !read.is_object(hud) || !read.word(hud + CurrentMenuOffset, &menu) ||
			!read.is_object(menu) || !read.word(menu, &vtable) || vtable == Symbol::__vt__13GOrderingMenu ||
			!read.word(NativeMinimap::MinimapMenuInstance, &map_menu) || map_menu == 0 ||
			!ReadFloat(read, GameTimeAddress, &time) || time <= 0.0f ||
			!read.word(PausedAddress, &paused) || (paused & 0xFF) != 0 || !read.word(WorldInstance, &world) ||
			!read.is_object(world) || !read.word(world + PlayerOffset, &player) || !read.is_object(player) ||
			MissionIntro::Runs(read.word))
		{
			return model;
		}
		model.shown = true;
		ReadUnits(read, &model.units);
		if (!model.units.empty())
		{
			model.lead_name = ReadUnitName(read, model.units.front().object);
			model.lead_reserve = ReadReserve(read, model.units.front().object);
		}
		ReadPointer(read, &model);
		ReadItems(read, menu, &model);
		ReadOffers(read, player, &model);
		MissionHudSpecials::ReadPrices(read, &model);
		model.faction = ReadFaction(read);
		u32 underway = 0;
		model.dropship_underway = read.word(player + DropshipUnderwayOffset, &underway) && (underway & 0xFF) != 0;
		read.word(player + SupplyUnderwayOffset, &model.supply_underway);
		ReadFloat(read, player + CreditsOffset, &model.credits);
		read.word(player + UnitCountOffset, &model.unit_count);
		read.word(player + UnitCapOffset, &model.unit_cap);
		for (u32 group = 0; group < model.groups.size(); group++)
			model.groups[group] = ReadGroup(read, player, group);
		return model;
	}
} // namespace AVPE
