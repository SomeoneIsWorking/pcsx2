// Validated AVP:E guest-object reads. Fork-local; not for upstream PCSX2.

#include "AVPE/GuestObjects.h"

#include "AVPE/GuestSymbols.h"

#include "vtlb.h"

#include <array>

namespace AVPE::GuestObjects
{
	static constexpr u32 TARGET_STATIC_BEGIN = 0x00100000; // The load address.
	static constexpr u32 TARGET_STATIC_END = 0x00400000;
	static constexpr u32 HANDLE_ARRAY = Symbol::TheHandleArray__7GObject;

	bool ReadBytes(const u32 address, void* const destination, const u32 size)
	{
		return vtlb_memSafeReadBytes(address, destination, size);
	}

	bool ReadWord(const u32 address, u32* value)
	{
		std::array<u8, 4> bytes{};
		if (!ReadBytes(address, bytes.data(), static_cast<u32>(bytes.size())))
			return false;
		*value = static_cast<u32>(bytes[0]) |
		         (static_cast<u32>(bytes[1]) << 8) |
		         (static_cast<u32>(bytes[2]) << 16) |
		         (static_cast<u32>(bytes[3]) << 24);
		return true;
	}

	bool IsPlausibleAddress(const u32 address)
	{
		return address >= TARGET_STATIC_BEGIN && address < Ps2MemSize::ExposedRam && (address & 3) == 0;
	}

	bool IsPlausibleObject(const u32 address)
	{
		u32 vtable = 0;
		return IsPlausibleAddress(address) && ReadWord(address, &vtable) &&
		       vtable >= TARGET_STATIC_BEGIN && vtable < TARGET_STATIC_END && (vtable & 3) == 0;
	}

	bool ResolveHandle(const u32 handle, u32* object)
	{
		if (handle == 0)
		{
			*object = 0;
			return true;
		}
		const u32 index = handle >> 16;
		return ReadWord(HANDLE_ARRAY + index * sizeof(u32), object) &&
		       IsPlausibleObject(*object);
	}

	bool IsFreedHandle(const u32 handle)
	{
		u32 object = 0;
		return handle != 0 && ReadWord(HANDLE_ARRAY + (handle >> 16) * sizeof(u32), &object) && object == 0;
	}

	bool ResolveMemberFunction(const u32 object, const u32 member_address, u32* function)
	{
		std::array<u32, 3> member{};
		if (!IsPlausibleObject(object) || !IsPlausibleAddress(member_address) ||
			!ReadBytes(member_address, member.data(), sizeof(member)))
		{
			return false;
		}
		if (member[2] != 0)
		{
			*function = member[2];
			return IsPlausibleAddress(*function);
		}
		if (member[0] != 0 || member[1] == 0 || (member[1] & 3) != 0)
			return false;

		u32 vtable = 0;
		return ReadWord(object, &vtable) && IsPlausibleAddress(vtable) &&
		       ReadWord(vtable + member[1], function) && IsPlausibleAddress(*function);
	}
} // namespace AVPE::GuestObjects
