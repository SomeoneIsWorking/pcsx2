// The Dropship Uplink's own names and descriptions of units and upgrades. Fork-local.

#include "AVPE/MissionHudTexts.h"

#include "AVPE/MissionHudModel.h"

#include <utility>
#include <vector>

namespace AVPE::MissionHudTexts
{
	namespace
	{
		constexpr u32 MaxObjects = 1024;
		constexpr u32 MaxFields = 128;
		constexpr u32 MaxDescription = 400;
		constexpr u32 OrderingButton = MissionHudModel::NameCrc("GOrderingButton");
		constexpr u32 UpgradeButton = MissionHudModel::NameCrc("GUpgradeButton");
		constexpr u32 CreateId = MissionHudModel::NameCrc("CreateId");
		constexpr u32 Heading = MissionHudModel::NameCrc("pTipHeading");
		constexpr u32 Description = MissionHudModel::NameCrc("pTipText");

		struct Pending
		{
			u32 object = 0;
			// The unit class of the button around it.
			u32 unit = 0;
		};
	} // namespace

	std::map<u32, MissionHudText> Read(const NativeInputCallbacks::Access& read, const u32 unit)
	{
		std::map<u32, MissionHudText> texts;
		u32 menu = 0;
		if (!read.word(unit + UnitMenuOffset, &menu))
			return texts;
		std::vector<Pending> pending{{.object = menu}};
		for (u32 seen = 0; !pending.empty() && seen < MaxObjects; seen++)
		{
			Pending current = pending.back();
			pending.pop_back();
			u32 type = 0;
			u32 field = 0;
			if (!read.word(current.object + ClassOffset, &type) || !read.word(current.object + DataOffset, &field))
				continue;
			u32 heading = 0;
			u32 description = 0;
			std::vector<u32> children;
			for (u32 count = 0; count < MaxFields && read.is_address(field); count++)
			{
				u32 name = 0;
				u32 size = 0;
				u32 value = 0;
				if (!read.word(field, &name) || name == 0 || !read.word(field + 4, &size) || !read.word(field + 8, &value))
					break;
				u32 vtable = 0;
				if (name == CreateId)
					current.unit = value;
				else if (name == Heading)
					heading = value;
				else if (name == Description)
					description = value;
				else if ((value & 3) == 0 && read.is_address(value) && read.word(value, &vtable) && vtable == Symbol::__vt__17CEmbeddedFillData)
					children.push_back(value);
				field += 8 + (size & 0xFFFF);
			}
			for (const u32 child : children)
				pending.push_back({child, current.unit});
			if (current.unit == 0)
				continue;
			if (type == OrderingButton)
			{
				texts[current.unit].name = MissionHudModel::ReadText(read, heading);
				texts[current.unit].description = MissionHudModel::ReadText(read, description, MaxDescription);
			}
			else if (type == UpgradeButton)
			{
				texts[current.unit].upgrade_name = MissionHudModel::ReadText(read, heading);
				texts[current.unit].upgrade_description = MissionHudModel::ReadText(read, description, MaxDescription);
			}
		}
		return texts;
	}
} // namespace AVPE::MissionHudTexts
