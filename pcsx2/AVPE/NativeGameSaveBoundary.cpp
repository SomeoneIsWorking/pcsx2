// AVP:E game-save BIOS/IOP capture boundary. Fork-local; not for upstream PCSX2.

#include "AVPE/NativeGameSaveBoundary.h"

#include "AVPE/AVPE.h"
#include "AVPE/GuestObjects.h"
#include "AVPE/GuestSymbols.h"
#include "AVPE/LoadTimingPoint.h"
#include "AVPE/NativeBiosTrace.h"
#include "AVPE/NativeProfileContract.h"
#include "AVPE/NativeSaveBackend.h"
#include "R5900.h"
#include "VMManager.h"

#include <atomic>
#include <condition_variable>
#include <iomanip>
#include <mutex>
#include <optional>
#include <sstream>
#include <string_view>
#include <vector>

namespace AVPE::NativeGameSaveBoundary
{
	namespace
	{
		constexpr std::string_view TargetSerial = "SLUS-20147";
		constexpr u32 TargetCrc = 0x64DA78A3;
		constexpr u32 ProfileSingletonAddress = Symbol::pThe__8CProfile;
		constexpr u32 SavePacifyProcessPc = Symbol::Process__15GSavePacifyMenuFv;
		constexpr u32 SaveGameEntryPc = Symbol::SaveGame__8CProfileFPCcPCcii;
		// The final two instructions are `jr ra; addiu sp, sp, 0xAF0`.
		// Sampling at the jump preserves the completed operation's v0 result.
		constexpr u32 SaveGameReturnPc = Symbol::CProfile_SaveGame_exit;

		std::mutex s_mutex;
		std::condition_variable s_completion;
		std::atomic_bool s_armed{false};
		std::optional<LoadTimingPoint::Point> s_entry;
		std::optional<LoadTimingPoint::Point> s_return;
		s32 s_result = 0;
		u64 s_ordinal = 0;
		u32 s_pacify_process_calls = 0;
		u32 s_sequence_errors = 0;
		std::string s_capture;

		std::optional<NativeProfileContract::Snapshot> s_profile;

		bool IsSupportedTarget()
		{
			return IsControlTest() && VMManager::GetDiscSerial() == TargetSerial &&
			       VMManager::GetDiscCRC() == TargetCrc;
		}

		bool IsCurrentProfile()
		{
			u32 profile = 0;
			return GuestObjects::ReadWord(ProfileSingletonAddress, &profile) && profile != 0 &&
			       cpuRegs.GPR.n.a0.UL[0] == profile;
		}

		std::string HexWord(const u32 value)
		{
			std::ostringstream stream;
			stream << std::hex << std::setfill('0') << std::setw(8) << std::uppercase << value;
			return stream.str();
		}

		std::string Hex(const std::vector<u8>& bytes)
		{
			std::ostringstream stream;
			stream << std::hex << std::setfill('0');
			for (const u8 byte : bytes)
				stream << std::setw(2) << static_cast<unsigned int>(byte);
			return stream.str();
		}

		void AppendPoint(std::string& json, const LoadTimingPoint::Point& point, const u32 pc)
		{
			json += "{\"pc\":" + std::to_string(pc);
			json += ",\"ordinal\":" + std::to_string(point.ordinal);
			json += ",\"ee_cycle\":" + std::to_string(point.ee_cycle);
			json += ",\"iop_cycle\":" + std::to_string(point.iop_cycle);
			json += ",\"frame\":" + std::to_string(point.frame);
			json += ",\"host_time_ns\":" + std::to_string(point.host_time_ns) + '}';
		}

		void AppendProfile(std::string& json, const NativeProfileContract::Snapshot& profile)
		{
			json += "{\"object\":\"0x";
			json += HexWord(profile.object);
			json += "\",\"data\":\"0x";
			json += HexWord(profile.data);
			json += "\",\"size\":" + std::to_string(profile.size);
			json += ",\"revision\":\"0x";
			json += HexWord(profile.revision);
			json += "\",\"slot_count\":" + std::to_string(profile.slot_count);
			json += ",\"payload_hex\":\"" + Hex(profile.payload) + "\"}";
		}

		std::string BuildResult(const std::string& trace)
		{
			std::string result = trace;
			if (result.empty() || result.back() != '}')
				result = "{}";
			result.pop_back();
			const bool complete = s_entry && s_return && s_sequence_errors == 0 &&
			                      s_return->ee_cycle > s_entry->ee_cycle &&
			                      s_return->iop_cycle >= s_entry->iop_cycle &&
			                      s_return->frame >= s_entry->frame &&
			                      s_return->host_time_ns > s_entry->host_time_ns;
			result += ",\"game_save_boundary\":{\"entry_pc\":" + std::to_string(SaveGameEntryPc);
			result += ",\"return_pc\":" + std::to_string(SaveGameReturnPc);
			result += ",\"pacify_process_pc\":" + std::to_string(SavePacifyProcessPc);
			result += ",\"pacify_process_calls\":" + std::to_string(s_pacify_process_calls);
			result += ",\"complete\":" + std::string(complete ? "true" : "false");
			result += ",\"succeeded\":" + std::string(complete && s_result == 0 ? "true" : "false");
			result += ",\"result\":" + std::to_string(s_result);
			result += ",\"sequence_errors\":" + std::to_string(s_sequence_errors);
			result += ",\"profile\":";
			if (s_profile)
				AppendProfile(result, *s_profile);
			else
				result += "null";
			result += ",\"entry\":";
			if (s_entry)
				AppendPoint(result, *s_entry, SaveGameEntryPc);
			else
				result += "null";
			result += ",\"return\":";
			if (s_return)
				AppendPoint(result, *s_return, SaveGameReturnPc);
			else
				result += "null";
			result += "}}";
			return result;
		}
	} // namespace

	bool Start()
	{
		if (!IsSupportedTarget())
			return false;
		// Control-test startup enables the general census. A game-save probe
		// must discard that pre-selection traffic until the exact title entry.
		NativeBiosTrace::SetEnabled(false);
		std::lock_guard lock(s_mutex);
		s_entry.reset();
		s_return.reset();
		s_result = 0;
		s_ordinal = 0;
		s_pacify_process_calls = 0;
		s_sequence_errors = 0;
		s_capture.clear();
		s_profile.reset();
		s_armed.store(true, std::memory_order_release);
		return true;
	}

	bool ShouldInstrumentEePc(const u32 pc)
	{
		// This runs while the recompiler translates blocks, before a control
		// request can arm the boundary. Runtime admission happens in Observe.
		return pc == SavePacifyProcessPc || pc == SaveGameEntryPc || pc == SaveGameReturnPc;
	}

	void ObserveEeExecution(const u32 pc)
	{
		if (pc == SaveGameEntryPc)
		{
			if (const auto profile = NativeProfileContract::CaptureCurrent())
				NativeSaveBackend::ObserveProfileEntry(*profile);
		}
		else if (pc == SaveGameReturnPc)
		{
			NativeSaveBackend::ObserveProfileReturn(cpuRegs.GPR.n.v0.SL[0]);
		}
		if (!s_armed.load(std::memory_order_acquire) || !IsSupportedTarget())
			return;
		std::lock_guard lock(s_mutex);
		if (!s_armed.load(std::memory_order_relaxed))
			return;
		if (pc == SavePacifyProcessPc)
		{
			++s_pacify_process_calls;
			return;
		}
		if (pc == SaveGameEntryPc)
		{
			if (!IsCurrentProfile())
				return;
			if (s_entry)
			{
				++s_sequence_errors;
				return;
			}
			// Capture only the title-owned save operation, not the UI action that
			// selected its slot.
			NativeBiosTrace::Reset();
			NativeBiosTrace::SetEnabled(true);
			s_profile = NativeProfileContract::CaptureCurrent();
			s_entry = LoadTimingPoint::CaptureNext(s_ordinal);
			return;
		}
		if (pc != SaveGameReturnPc || !s_entry || s_return)
			return;
		s_return = LoadTimingPoint::CaptureNext(s_ordinal);
		s_result = cpuRegs.GPR.n.v0.SL[0];
		s_armed.store(false, std::memory_order_release);
		s_capture = BuildResult(NativeBiosTrace::SnapshotAndDisableJson());
		s_completion.notify_all();
	}

	std::string CaptureJson(const std::chrono::milliseconds timeout)
	{
		std::unique_lock lock(s_mutex);
		if (s_capture.empty() && !s_completion.wait_for(lock, timeout, []() { return !s_capture.empty(); }))
		{
			s_armed.store(false, std::memory_order_release);
			s_capture = BuildResult(NativeBiosTrace::SnapshotAndDisableJson());
		}
		return s_capture;
	}
} // namespace AVPE::NativeGameSaveBoundary
