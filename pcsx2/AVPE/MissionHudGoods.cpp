// What the guest's ordering menu sells, in its own words. Fork-local.

#include "AVPE/MissionHudGoods.h"

#include "AVPE/MissionHudModel.h"

#include <unordered_set>
#include <utility>

namespace AVPE::MissionHudGoods
{
	namespace
	{
		constexpr u32 MaxObjects = 1024;
		constexpr u32 MaxFields = 128;
		constexpr u32 MaxDescription = 400;

		// The fields of one embedded object that matter here, and the objects inside it.
		struct Object
		{
			u32 type = 0;
			u32 id = 0;
			u32 cost = 0;
			u32 model = 0;
			u32 upgrade_model = 0;
			std::string heading;
			std::string text;
			std::vector<u32> children;
		};

		Object ReadObject(const NativeInputCallbacks::Access& read, const u32 address)
		{
			Object object;
			u32 field = 0;
			if (!read.word(address + ClassOffset, &object.type) || !read.word(address + DataOffset, &field))
				return object;
			for (u32 count = 0; count < MaxFields && read.is_address(field); count++)
			{
				u32 name = 0;
				u32 size = 0;
				u32 value = 0;
				if (!read.word(field, &name) || name == 0 || !read.word(field + 4, &size) || !read.word(field + 8, &value))
					break;
				u32 vtable = 0;
				if (name == MissionHudModel::NameCrc("CreateId"))
					object.id = value;
				else if (name == MissionHudModel::NameCrc("Cost"))
					object.cost = value;
				else if (name == MissionHudModel::NameCrc("p3dResource"))
					object.model = value;
				else if (name == MissionHudModel::NameCrc("p3dResourceUpgrade"))
					object.upgrade_model = value;
				else if (name == MissionHudModel::NameCrc("pTipHeading"))
					object.heading = MissionHudModel::ReadText(read, value);
				else if (name == MissionHudModel::NameCrc("pTipText"))
					object.text = MissionHudModel::ReadText(read, value, MaxDescription);
				else if ((value & 3) == 0 && read.is_address(value) && read.word(value, &vtable) && vtable == Symbol::__vt__17CEmbeddedFillData)
					object.children.push_back(value);
				field += 8 + (size & 0xFFFF);
			}
			return object;
		}
	} // namespace

	std::vector<MissionHudGood> Read(const NativeInputCallbacks::Access& read, const u32 unit)
	{
		std::vector<MissionHudGood> goods;
		u32 menu = 0;
		if (!read.word(unit + UnitMenuOffset, &menu))
			return goods;
		std::vector<u32> pending{menu};
		// Menus name each other in circles.
		std::unordered_set<u32> seen;
		while (!pending.empty() && seen.size() < MaxObjects)
		{
			const u32 address = pending.back();
			pending.pop_back();
			if (!seen.insert(address).second)
				continue;
			const Object object = ReadObject(read, address);
			if (object.type != MissionHudModel::NameCrc("GOrderingButton"))
			{
				pending.insert(pending.end(), object.children.rbegin(), object.children.rend());
				continue;
			}
			MissionHudGood good{.id = object.id, .name = object.heading, .description = object.text, .model = object.model, .upgrade_model = object.upgrade_model};
			for (const u32 child : object.children)
			{
				const Object upgrade = ReadObject(read, child);
				if (upgrade.type != MissionHudModel::NameCrc("GUpgradeButton") && upgrade.type != MissionHudModel::NameCrc("GUpgradeVisionModeButton"))
					continue;
				good.upgrade_name = upgrade.heading;
				good.upgrade_description = upgrade.text;
				good.upgrade_cost = upgrade.cost;
			}
			goods.push_back(std::move(good));
		}
		return goods;
	}
} // namespace AVPE::MissionHudGoods
