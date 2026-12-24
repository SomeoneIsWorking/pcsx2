// AVPE guest-call execution boundary. Fork-local; not for upstream PCSX2.

#pragma once

#include "common/Pcsx2Defs.h"

#include <array>
#include <functional>
#include <span>
#include <vector>

namespace AVPE::EECallShuttle
{
	enum class Status : u8
	{
		Success,
		InvalidRequest,
		WrongGame,
		VMUnavailable,
		UnsupportedCPU,
		Busy,
		Faulted,
		GuestMemoryError,
		CycleBudgetExceeded,
		Interrupted,
	};

	enum class DeferredState : u8
	{
		Idle,
		Queued,
		Running,
		Completed,
		Failed,
	};

	struct Request
	{
		u32 function = 0;
		std::array<u64, 4> arguments{};
		// $f12, the first floating-point argument.
		float float_argument = 0.0f;
		u64 cycle_budget = 3'000'000;
		// Any other call waits for the guest to be between two frames, but not for long.
		// Optional caller-function interval for calls whose lifetime must remain
		// on a particular guest owner (for example, a movie's reader thread).
		u32 caller_begin = 0;
		u32 caller_end = 0;
		// Read-only CPU-thread lifetime check, evaluated immediately before
		// installing a queued call's context. Empty means no additional policy.
		std::function<bool()> can_execute;
		// Bytes for the callee to read, on its stack while the call lasts, and the argument that points at them.
		std::vector<u8> buffer;
		u32 buffer_argument = 0;
	};

	// The guest compares whole registers, where a 32-bit value is sign-extended.
	inline u64 Argument(const u32 value)
	{
		return static_cast<u64>(static_cast<s64>(static_cast<s32>(value)));
	}

	inline Request CallOf(const u32 function, const u32 a0, const u32 a1 = 0)
	{
		return {.function = function, .arguments = {Argument(a0), Argument(a1), 0, 0}};
	}

	struct Result
	{
		Status status = Status::Interrupted;
		u64 v0 = 0;
		u64 v1 = 0;
		float f0 = 0.0f;
		u32 return_pc = 0;
		u32 stopped_pc = 0;
		u32 last_avpe_text_pc = 0;
		u32 staging_address = 0;
		u64 elapsed_cycles = 0;
		bool stack_restored = true;
		const char* error = "";

		bool Succeeded() const { return status == Status::Success; }
	};

	struct DeferredTicket
	{
		Status status = Status::Interrupted;
		u64 id = 0;
		const char* error = "";

		bool Accepted() const { return status == Status::Success; }
	};

	struct DeferredSnapshot
	{
		DeferredState state = DeferredState::Idle;
		u64 id = 0;
		Result result;
	};

	// May be called from a non-CPU thread. The request is dispatched synchronously
	// to the VM thread and the interrupted EE architectural context is restored.
	Result Call(const Request& request);

	class Transaction final
	{
	public:
		Result Call(const Request& request);
		Result CallWithStackBuffer(const Request& request, u32 argument_index, std::span<const u8> bytes);
		// Busy while any deferred call is pending, so a later request replaces nothing.
		DeferredTicket QueueDeferred(const Request& request);
		// The calls run in order after every ticket admitted before them.
		DeferredTicket QueueDeferredInOrder(std::vector<Request> requests);

	private:
		Transaction() = default;
		friend void RunTransaction(const std::function<void(Transaction&)>& operation);
	};

	// Runs one cohesive operation under a single blocking CPU-thread dispatch.
	// Transaction is the only CPU-thread execution token exposed to AVPE owners.
	void RunTransaction(const std::function<void(Transaction&)>& operation);
	DeferredSnapshot GetDeferredSnapshot();

	// VMManager brackets the outer CPU executor. Admission from a host event
	// only queues data; guest context is installed after that event unwinds.
	void BeginVmExecution();
	void EndVmExecution();
	bool CanInstallDeferredContext(u32 pc, u32 stack_pointer, bool exception_active, const Request& request = {});
	// Whether the guest waits for the screen, with nothing half done.
	bool IsBetweenFrames(u32 pc);
	// Films and loading never wait for the screen, so a call that has waited this many cycles goes anywhere.
	bool MayInterrupt(u32 pc, u64 waited_cycles);
	bool CancelQueuedCall(u64 id);
	// Called before CPU event processing starts, never from inside an event.
	bool YieldForQueuedCall();

	// CPU-core boundary hook. A deferred call runs through the ordinary VM
	// scheduler, then this restores the interrupted architectural context before
	// the original return PC executes.
	bool TryCompleteDeferredCall(u32 pc);

	// Interpreter-only observation for the currently active bounded call. This
	// retains the final AVP:E text PC even when guest scheduling later enters
	// the EE BIOS idle thread.
	void ObserveExecuteUntilPc(u32 pc);

	// A timed-out call may have partial guest-memory effects. Loading a known
	// state is the only operation which makes subsequent calls trustworthy.
	void ResetAfterStateLoad();
} // namespace AVPE::EECallShuttle
