// AVP:E live CProfile contract. Fork-local; not for upstream PCSX2.

#include "AVPE/NativeProfileContract.h"

#include "AVPE/GameIdentity.h"
#include "AVPE/GuestObjects.h"
#include "AVPE/GuestSymbols.h"
#include "R5900.h"
#include "VMManager.h"
#include "vtlb.h"

#include <optional>
#include <string_view>

namespace AVPE::NativeProfileContract
{
	namespace
	{
		constexpr u32 kProfileSingletonAddress = Symbol::pThe__8CProfile;
		constexpr u32 kMaximumPayloadBytes = 0x2000;
		constexpr u32 kProfilePayloadBytes = 0x20;
		constexpr u32 kProfileRevision = 0x1CD9DEE3;
		constexpr u32 kProfileSlotCount = 4;
	} // namespace

	std::optional<Snapshot> CaptureObject(const u32 object)
	{
		if (object == 0 || !GuestObjects::IsPlausibleAddress(object))
			return std::nullopt;

		Snapshot snapshot;
		snapshot.object = object;
		if (!GuestObjects::ReadWord(object + 0x18, &snapshot.data) ||
			!GuestObjects::ReadWord(object + 0x1C, &snapshot.size) ||
			!GuestObjects::ReadWord(object + 0x20, &snapshot.revision) ||
			!GuestObjects::ReadWord(object + 0x24, &snapshot.slot_count) || snapshot.data == 0 ||
			snapshot.size == 0 || snapshot.size > kMaximumPayloadBytes ||
			!GuestObjects::IsPlausibleAddress(snapshot.data))
			return std::nullopt;

		snapshot.payload.resize(snapshot.size);
		if (!GuestObjects::ReadBytes(snapshot.data, snapshot.payload.data(), snapshot.size))
			return std::nullopt;
		return snapshot;
	}

	std::optional<Snapshot> CaptureCurrent()
	{
		if (VMManager::GetDiscSerial() != GameIdentity::Serial || VMManager::GetDiscCRC() != GameIdentity::ProgramSum)
			return std::nullopt;

		u32 profile = 0;
		if (!GuestObjects::ReadWord(kProfileSingletonAddress, &profile) || profile == 0 ||
			cpuRegs.GPR.n.a0.UL[0] != profile)
			return std::nullopt;
		return CaptureObject(profile);
	}
} // namespace AVPE::NativeProfileContract
