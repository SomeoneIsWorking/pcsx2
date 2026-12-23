// AVPE guest-call execution boundary. Fork-local; not for upstream PCSX2.

#include "AVPE/EECallShuttle.h"

#include "AVPE/GuestSymbols.h"
#include "AVPE/NativeHostYield.h"

#include "Host.h"
#include "R5900.h"
#include "VMManager.h"
#include "VU.h"
#include "vtlb.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <deque>
#include <iterator>
#include <optional>

namespace AVPE::EECallShuttle
{
	static constexpr const char* TARGET_SERIAL = "SLUS-20147";
	static constexpr u32 TARGET_CRC = 0x64DA78A3;
	static constexpr u32 TARGET_TEXT_BEGIN = 0x00100000; // The load address.
	static constexpr u32 TARGET_TEXT_END = Symbol::MapTopEdge; // The first uninitialised object.
	static constexpr u64 MAX_CYCLE_BUDGET = 30'000'000;
	static constexpr u64 LONGEST_WAIT_FOR_FRAME_END = 15'000'000; // Three frames.
	static constexpr u32 GUEST_CALL_FRAME_SIZE = 0x100;
	static constexpr u32 GUEST_ARGUMENT_HOME_SIZE = 0x10;
	static constexpr u32 GUEST_STACK_BUFFER_SIZE = GUEST_CALL_FRAME_SIZE - GUEST_ARGUMENT_HOME_SIZE;
	static std::atomic_bool s_faulted{false};
	static std::atomic_bool s_active{false};
	static bool s_vm_executing = false;
	static u32 s_last_avpe_text_pc = 0;

	static constexpr size_t MAX_WAITING_TICKETS = 8;

	struct DeferredCall
	{
		// A ticket's calls run one after another; request is the current one.
		Request request;
		std::vector<Request> rest;
		DeferredState state = DeferredState::Idle;
		u64 id = 0;
		u64 next_id = 1;
		// When the current call began to wait.
		u64 queued_cycle = 0;
		cpuRegisters saved_cpu{};
		fpuRegisters saved_fpu{};
		VURegs saved_vu0{};
		std::array<u8, GUEST_CALL_FRAME_SIZE> saved_stack{};
		u32 stack_address = 0;
		u32 return_pc = 0;
		Result result{};
	};

	static DeferredCall s_deferred;

	struct WaitingTicket
	{
		u64 id = 0;
		std::vector<Request> requests;
	};

	// In-order tickets admitted while another ticket was pending.
	static std::deque<WaitingTicket> s_waiting;

	class ActiveCallGuard final
	{
	public:
		ActiveCallGuard()
			: m_acquired(!s_active.exchange(true, std::memory_order_acq_rel))
		{
		}

		~ActiveCallGuard()
		{
			if (m_acquired)
				s_active.store(false, std::memory_order_release);
		}

		bool Acquired() const { return m_acquired; }

	private:
		bool m_acquired;
	};

	class GuestStackFrame final
	{
	public:
		bool Stage(const std::span<const u8> bytes)
		{
			if (bytes.empty() || bytes.size() > GUEST_STACK_BUFFER_SIZE)
				return false;

			const u32 interrupted_sp = cpuRegs.GPR.n.sp.UL[0];
			if ((interrupted_sp & 0xf) != 0 || interrupted_sp < GUEST_CALL_FRAME_SIZE)
				return false;

			m_address = interrupted_sp - GUEST_CALL_FRAME_SIZE;
			const u32 frame_end = m_address + GUEST_CALL_FRAME_SIZE - 1;
			if (frame_end < m_address)
				return false;

			// AVP:E's user stack is in the direct low EE main-RAM mapping. Do not
			// use vtlb_V2P here: its ppmap is optional and absent for this title.
			if (m_address >= Ps2MemSize::ExposedRam || frame_end >= Ps2MemSize::ExposedRam)
				return false;

			if (!vtlb_memSafeReadBytes(m_address, m_original.data(), m_original.size()))
				return false;
			m_staged = m_original;
			std::memcpy(m_staged.data() + GUEST_ARGUMENT_HOME_SIZE, bytes.data(), bytes.size());
			if (!vtlb_memSafeWriteBytes(m_address, m_staged.data(), m_staged.size()) ||
				vtlb_memSafeCmpBytes(m_address, m_staged.data(), m_staged.size()) != 0)
			{
				m_restore_failed = !RestoreBytes();
				return false;
			}

			cpuRegs.GPR.n.sp.UD[1] = 0;
			cpuRegs.GPR.n.sp.UL[0] = m_address;
			m_active = true;
			return true;
		}

		bool Restore()
		{
			if (!m_active)
				return !m_restore_failed;
			m_active = false;
			m_restore_failed = !RestoreBytes();
			return !m_restore_failed;
		}

		u32 DataAddress() const { return m_address == 0 ? 0 : m_address + GUEST_ARGUMENT_HOME_SIZE; }

	private:
		bool RestoreBytes()
		{
			return vtlb_memSafeWriteBytes(m_address, m_original.data(), m_original.size()) &&
			       vtlb_memSafeCmpBytes(m_address, m_original.data(), m_original.size()) == 0;
		}

		std::array<u8, GUEST_CALL_FRAME_SIZE> m_original{};
		std::array<u8, GUEST_CALL_FRAME_SIZE> m_staged{};
		u32 m_address = 0;
		bool m_active = false;
		bool m_restore_failed = false;
	};

	static Result Fail(const Status status, const char* error)
	{
		return {.status = status, .error = error};
	}

	static Result ValidateRequest(const Request& request)
	{
		if ((request.function & 3) != 0 || request.function < TARGET_TEXT_BEGIN ||
			request.function >= TARGET_TEXT_END)
		{
			return Fail(Status::InvalidRequest, "function must be an aligned address in the AVP:E executable text");
		}
		if (request.cycle_budget == 0 || request.cycle_budget > MAX_CYCLE_BUDGET)
			return Fail(Status::InvalidRequest, "cycle budget must be in 1..30000000");
		if ((request.caller_begin != 0 || request.caller_end != 0) &&
			(request.caller_begin < TARGET_TEXT_BEGIN || request.caller_end > TARGET_TEXT_END ||
				request.caller_begin >= request.caller_end || ((request.caller_begin | request.caller_end) & 3) != 0))
			return Fail(Status::InvalidRequest, "deferred caller interval must be aligned AVP:E executable text");
		if (!request.buffer.empty() &&
			(request.buffer_argument >= request.arguments.size() || request.buffer.size() > GUEST_STACK_BUFFER_SIZE))
			return Fail(Status::InvalidRequest, "guest stack argument must name a0..a3 and contain at most 240 bytes");
		if (s_faulted.load(std::memory_order_acquire))
			return Fail(Status::Faulted, "EE call shuttle is faulted; load a known state before another call");
		if (!VMManager::HasValidVM())
			return Fail(Status::VMUnavailable, "no valid VM");
		if (VMManager::GetDiscSerial() != TARGET_SERIAL || VMManager::GetDiscCRC() != TARGET_CRC)
			return Fail(Status::WrongGame, "loaded executable is not the supported AVP:E revision");
		if (Cpu == nullptr || Cpu->ExecuteUntil == nullptr)
			return Fail(Status::UnsupportedCPU, "active EE engine cannot execute to a call boundary");
		return {.status = Status::Success};
	}

	static void PreserveAdvancedTiming(const cpuRegisters& completed)
	{
		cpuRegs.PERF = completed.PERF;
		std::copy(std::begin(completed.eCycle), std::end(completed.eCycle), std::begin(cpuRegs.eCycle));
		std::copy(std::begin(completed.sCycle), std::end(completed.sCycle), std::begin(cpuRegs.sCycle));
		cpuRegs.cycle = completed.cycle;
		cpuRegs.interrupt = completed.interrupt;
		cpuRegs.tempcycles = completed.tempcycles;
		cpuRegs.dmastall = completed.dmastall;
		cpuRegs.nextEventCycle = completed.nextEventCycle;
		cpuRegs.lastEventCycle = completed.lastEventCycle;
		cpuRegs.lastCOP0Cycle = completed.lastCOP0Cycle;
		cpuRegs.lastPERFCycle[0] = completed.lastPERFCycle[0];
		cpuRegs.lastPERFCycle[1] = completed.lastPERFCycle[1];
		cpuRegs.CP0.n.Random = completed.CP0.n.Random;
		cpuRegs.CP0.n.Count = completed.CP0.n.Count;
		cpuRegs.CP0.n.Cause = completed.CP0.n.Cause;
	}

	static Result CallOnCPUThread(const Request& request)
	{
		const Result validation = ValidateRequest(request);
		if (!validation.Succeeded())
			return validation;
		if (request.caller_begin != 0 || request.can_execute)
			return Fail(Status::InvalidRequest, "caller-scoped requests require deferred execution");
		if (s_deferred.state == DeferredState::Running || s_deferred.state == DeferredState::Queued)
			return Fail(Status::Busy, "a deferred EE call is still running");
		ActiveCallGuard active_call;
		if (!active_call.Acquired())
			return Fail(Status::InvalidRequest, "nested EE calls are not supported");

		const cpuRegisters saved_cpu = cpuRegs;
		const fpuRegisters saved_fpu = fpuRegs;
		const VURegs saved_vu0 = VU0;
		const u32 return_pc = saved_cpu.pc;
		GuestStackFrame stack_frame;
		if (!request.buffer.empty() && !stack_frame.Stage(request.buffer))
		{
			const bool restored = stack_frame.Restore();
			if (!restored)
				s_faulted.store(true, std::memory_order_release);
			return {
				.status = Status::GuestMemoryError,
				.staging_address = stack_frame.DataAddress(),
				.stack_restored = restored,
				.error = restored ? "guest stack frame is not writable main RAM" :
			                        "guest stack staging failed and exact restoration could not be verified",
			};
		}

		for (u32 i = 0; i < request.arguments.size(); ++i)
		{
			cpuRegs.GPR.r[4 + i].UD[1] = 0;
			cpuRegs.GPR.r[4 + i].UD[0] = request.arguments[i];
		}
		fpuRegs.fpr[12].f = request.float_argument;
		if (!request.buffer.empty())
			cpuRegs.GPR.r[4 + request.buffer_argument].UD[0] = stack_frame.DataAddress();
		cpuRegs.GPR.n.ra.UD[1] = 0;
		cpuRegs.GPR.n.ra.UL[0] = return_pc;
		cpuRegs.pc = request.function;
		cpuRegs.code = 0;
		cpuRegs.IsDelaySlot = 0;
		cpuRegs.branch = 0;
		cpuRegs.pcWriteback = 0;

		s_last_avpe_text_pc = 0;
		const EEExecutionResult execution = Cpu->ExecuteUntil(return_pc, request.cycle_budget);
		const cpuRegisters completed_cpu = cpuRegs;
		const u64 v0 = completed_cpu.GPR.n.v0.UD[0];
		const u64 v1 = completed_cpu.GPR.n.v1.UD[0];
		const float f0 = fpuRegs.fpr[0].f;
		const u32 stopped_pc = completed_cpu.pc;
		const u64 elapsed_cycles = completed_cpu.cycle - saved_cpu.cycle;

		cpuRegs = saved_cpu;
		fpuRegs = saved_fpu;
		VU0 = saved_vu0;
		PreserveAdvancedTiming(completed_cpu);
		const bool stack_restored = stack_frame.Restore();

		Result result = {
			.v0 = v0,
			.v1 = v1,
			.f0 = f0,
			.return_pc = return_pc,
			.stopped_pc = stopped_pc,
			.last_avpe_text_pc = s_last_avpe_text_pc,
			.staging_address = request.buffer.empty() ? 0 : stack_frame.DataAddress(),
			.elapsed_cycles = elapsed_cycles,
			.stack_restored = stack_restored,
		};
		if (!stack_restored)
		{
			result.status = Status::GuestMemoryError;
			result.error = "guest call returned but exact stack restoration could not be verified";
			s_faulted.store(true, std::memory_order_release);
			return result;
		}
		switch (execution)
		{
			case EEExecutionResult::ReachedTarget:
				result.status = Status::Success;
				return result;
			case EEExecutionResult::CycleBudgetExceeded:
				result.status = Status::CycleBudgetExceeded;
				result.error = "guest call exceeded its EE cycle budget; reload a known state before continuing";
				s_faulted.store(true, std::memory_order_release);
				return result;
			case EEExecutionResult::Interrupted:
				result.status = Status::Interrupted;
				result.error = "guest execution was interrupted; reload a known state before continuing";
				s_faulted.store(true, std::memory_order_release);
				return result;
		}
		s_faulted.store(true, std::memory_order_release);
		return Fail(Status::Interrupted, "unknown EE execution result");
	}

	static bool DeferredPending()
	{
		return s_deferred.state == DeferredState::Running || s_deferred.state == DeferredState::Queued;
	}

	static u64 NextDeferredId()
	{
		const u64 id = s_deferred.next_id++;
		if (s_deferred.next_id == 0)
			s_deferred.next_id = 1;
		return id;
	}

	static void StartTicket(const u64 id, std::vector<Request> requests)
	{
		s_deferred.request = requests.front();
		requests.erase(requests.begin());
		s_deferred.rest = std::move(requests);
		s_deferred.result = {};
		s_deferred.id = id;
		s_deferred.queued_cycle = cpuRegs.cycle;
		s_deferred.state = DeferredState::Queued;
	}

	// The next waiting ticket starts once the current one has finished.
	static void StartWaitingTicket()
	{
		if (DeferredPending() || s_waiting.empty())
			return;
		WaitingTicket ticket = std::move(s_waiting.front());
		s_waiting.pop_front();
		StartTicket(ticket.id, std::move(ticket.requests));
	}

	static DeferredTicket QueueDeferredOnCPUThread(std::vector<Request> requests, const bool in_order)
	{
		if (requests.empty())
			return {.status = Status::InvalidRequest, .error = "a deferred ticket needs at least one call"};
		for (const Request& request : requests)
		{
			const Result validation = ValidateRequest(request);
			if (!validation.Succeeded())
				return {.status = validation.status, .error = validation.error};
		}
		if (VMManager::GetState() != VMState::Running)
			return {.status = Status::VMUnavailable, .error = "VM must be running for a deferred EE call"};
		const bool pending = DeferredPending() || !s_waiting.empty();
		if (s_active.load(std::memory_order_acquire) || (pending && !in_order))
			return {.status = Status::Busy, .error = "another EE call is still running"};
		if (pending && s_waiting.size() >= MAX_WAITING_TICKETS)
			return {.status = Status::Busy, .error = "too many deferred EE calls are waiting"};
		if (s_vm_executing && !eeEventTestIsActive)
			return {.status = Status::InvalidRequest, .error = "deferred admission requires a host event or idle VM boundary"};

		const u64 id = NextDeferredId();
		if (pending)
		{
			s_waiting.push_back({.id = id, .requests = std::move(requests)});
			return {.status = Status::Success, .id = id};
		}
		StartTicket(id, std::move(requests));
		// VSync input polling is inside counter processing. Its remaining
		// interrupts must finish before we replace the EE architectural context.
		if (s_vm_executing)
			Cpu->ExitExecution();
		return {.status = Status::Success, .id = id};
	}

	static DeferredTicket PrepareQueuedCall()
	{
		const Request& request = s_deferred.request;
		const Result validation = ValidateRequest(request);
		if (!validation.Succeeded())
			return {.status = validation.status, .error = validation.error};
		if (request.can_execute && !request.can_execute())
			return {.status = Status::Interrupted, .error = "queued guest call owner no longer permits execution"};

		const u32 interrupted_sp = cpuRegs.GPR.n.sp.UL[0];
		if ((interrupted_sp & 0xf) != 0 || interrupted_sp < GUEST_CALL_FRAME_SIZE)
			return {.status = Status::GuestMemoryError, .error = "interrupted guest stack is not aligned"};
		const u32 stack_address = interrupted_sp - GUEST_CALL_FRAME_SIZE;
		if (stack_address >= Ps2MemSize::ExposedRam ||
			stack_address + GUEST_CALL_FRAME_SIZE > Ps2MemSize::ExposedRam ||
			!vtlb_memSafeReadBytes(stack_address, s_deferred.saved_stack.data(), s_deferred.saved_stack.size()))
		{
			return {.status = Status::GuestMemoryError, .error = "guest call frame is not readable main RAM"};
		}
		if (!request.buffer.empty() &&
			!vtlb_memSafeWriteBytes(stack_address + GUEST_ARGUMENT_HOME_SIZE, request.buffer.data(), static_cast<u32>(request.buffer.size())))
		{
			return {.status = Status::GuestMemoryError, .error = "guest call frame is not writable main RAM"};
		}

		s_deferred.saved_cpu = cpuRegs;
		s_deferred.saved_fpu = fpuRegs;
		s_deferred.saved_vu0 = VU0;
		s_deferred.stack_address = stack_address;
		s_deferred.return_pc = cpuRegs.pc;
		s_deferred.result = {};

		for (u32 i = 0; i < request.arguments.size(); ++i)
		{
			cpuRegs.GPR.r[4 + i].UD[1] = 0;
			cpuRegs.GPR.r[4 + i].UD[0] = request.arguments[i];
		}
		fpuRegs.fpr[12].f = request.float_argument;
		if (!request.buffer.empty())
			cpuRegs.GPR.r[4 + request.buffer_argument].UD[0] = stack_address + GUEST_ARGUMENT_HOME_SIZE;
		cpuRegs.GPR.n.sp.UD[1] = 0;
		cpuRegs.GPR.n.sp.UL[0] = stack_address;
		cpuRegs.GPR.n.ra.UD[1] = 0;
		cpuRegs.GPR.n.ra.UL[0] = s_deferred.return_pc;
		cpuRegs.pc = request.function;
		cpuRegs.code = 0;
		cpuRegs.IsDelaySlot = 0;
		cpuRegs.branch = 0;
		cpuRegs.pcWriteback = 0;
		s_deferred.state = DeferredState::Running;

		// Force return through the restoration hook even if this PC already has
		// a linked recompiler block. We are outside Cpu->Execute here, so no
		// event/interrupt handler can overwrite the newly installed call context.
		Cpu->Clear(s_deferred.return_pc, 1);
		return {.status = Status::Success, .id = s_deferred.id};
	}

	bool CanInstallDeferredContext(const u32 pc, const u32 stack_pointer, const bool exception_active, const Request& request)
	{
		return !exception_active && pc >= TARGET_TEXT_BEGIN && pc < TARGET_TEXT_END &&
		       (pc & 3) == 0 && (stack_pointer & 0xF) == 0 &&
		       stack_pointer >= GUEST_CALL_FRAME_SIZE && stack_pointer <= Ps2MemSize::ExposedRam &&
		       (request.caller_begin == 0 || (pc >= request.caller_begin && pc < request.caller_end));
	}

	bool IsBetweenFrames(const u32 pc)
	{
		return pc >= Symbol::VSync && pc < Symbol::VSync2 + Symbol::VSync2_size;
	}

	bool MayInterrupt(const u32 pc, const u64 waited_cycles)
	{
		// Inside a frame the guest may be working out its units' paths, and would then write over a new order.
		return IsBetweenFrames(pc) || waited_cycles >= LONGEST_WAIT_FOR_FRAME_END;
	}

	static bool DeferredContextReady()
	{
		if (s_deferred.request.caller_begin == 0 && !MayInterrupt(cpuRegs.pc, cpuRegs.cycle - s_deferred.queued_cycle))
			return false;
		return CanInstallDeferredContext(cpuRegs.pc, cpuRegs.GPR.n.sp.UL[0],
			cpuRegs.CP0.n.Status.b.EXL || cpuRegs.CP0.n.Status.b.ERL, s_deferred.request);
	}

	bool CancelQueuedCall(const u64 id)
	{
		if (s_deferred.state != DeferredState::Queued || id == 0 || id != s_deferred.id)
			return false;
		s_deferred.state = DeferredState::Failed;
		s_deferred.rest.clear();
		s_deferred.result = Fail(Status::Interrupted, "queued guest call invalidated by its owner");
		return true;
	}

	bool YieldForQueuedCall()
	{
		StartWaitingTicket();
		if (s_vm_executing && !eeEventTestIsActive &&
			s_deferred.state == DeferredState::Queued && DeferredContextReady())
		{
			Cpu->ExitExecution();
			return true;
		}
		return false;
	}

	void BeginVmExecution()
	{
		StartWaitingTicket();
		if (s_deferred.state == DeferredState::Queued && DeferredContextReady())
		{
			const auto prepared = PrepareQueuedCall();
			if (!prepared.Accepted())
			{
				s_deferred.state = DeferredState::Failed;
				s_deferred.rest.clear();
				s_deferred.result = Fail(prepared.status, prepared.error);
			}
		}
		s_vm_executing = true;
	}

	void EndVmExecution()
	{
		s_vm_executing = false;
	}

	bool TryCompleteDeferredCall(const u32 pc)
	{
		if (s_deferred.state != DeferredState::Running || pc != s_deferred.return_pc)
			return false;

		const cpuRegisters completed_cpu = cpuRegs;
		const bool stack_restored =
			vtlb_memSafeWriteBytes(s_deferred.stack_address, s_deferred.saved_stack.data(),
				s_deferred.saved_stack.size()) &&
			vtlb_memSafeCmpBytes(s_deferred.stack_address, s_deferred.saved_stack.data(),
				s_deferred.saved_stack.size()) == 0;
		const u64 v0 = completed_cpu.GPR.n.v0.UD[0];
		const u64 v1 = completed_cpu.GPR.n.v1.UD[0];
		const float f0 = fpuRegs.fpr[0].f;
		const u64 elapsed_cycles = completed_cpu.cycle - s_deferred.saved_cpu.cycle;

		cpuRegs = s_deferred.saved_cpu;
		fpuRegs = s_deferred.saved_fpu;
		VU0 = s_deferred.saved_vu0;
		PreserveAdvancedTiming(completed_cpu);

		s_deferred.result = {
			.status = stack_restored ? Status::Success : Status::GuestMemoryError,
			.v0 = v0,
			.v1 = v1,
			.f0 = f0,
			.stopped_pc = pc,
			.staging_address = s_deferred.stack_address,
			.elapsed_cycles = elapsed_cycles,
			.stack_restored = stack_restored,
			.error = stack_restored ? "" : "deferred guest call returned but exact stack restoration failed",
		};
		s_deferred.state = stack_restored ? DeferredState::Completed : DeferredState::Failed;
		if (!stack_restored)
		{
			s_faulted.store(true, std::memory_order_release);
		}
		else if (!s_deferred.rest.empty())
		{
			// The ticket's next call installs at the next safe boundary, as the first did.
			s_deferred.request = s_deferred.rest.front();
			s_deferred.rest.erase(s_deferred.rest.begin());
			s_deferred.queued_cycle = cpuRegs.cycle;
			s_deferred.state = DeferredState::Queued;
		}
		return true;
	}

	void ObserveExecuteUntilPc(const u32 pc)
	{
		if (pc >= TARGET_TEXT_BEGIN && pc < TARGET_TEXT_END)
			s_last_avpe_text_pc = pc;
	}

	Result Transaction::Call(const Request& request)
	{
		return CallOnCPUThread(request);
	}

	Result Transaction::CallWithStackBuffer(
		const Request& request, const u32 argument_index, const std::span<const u8> bytes)
	{
		if (bytes.empty())
			return Fail(Status::InvalidRequest, "a guest stack argument needs bytes");
		Request with_buffer = request;
		with_buffer.buffer.assign(bytes.begin(), bytes.end());
		with_buffer.buffer_argument = argument_index;
		return CallOnCPUThread(with_buffer);
	}

	DeferredTicket Transaction::QueueDeferred(const Request& request)
	{
		return QueueDeferredOnCPUThread({request}, false);
	}

	DeferredTicket Transaction::QueueDeferredInOrder(std::vector<Request> requests)
	{
		return QueueDeferredOnCPUThread(std::move(requests), true);
	}

	void RunTransaction(const std::function<void(Transaction&)>& operation)
	{
		NativeHostYield::Request();
		Host::RunOnCPUThread([&operation]() {
			Transaction transaction;
			operation(transaction);
			NativeHostYield::CompleteRequest();
		},
			true);
	}

	Result Call(const Request& request)
	{
		Result result;
		RunTransaction([&result, &request](Transaction& transaction) { result = transaction.Call(request); });
		return result;
	}

	DeferredSnapshot GetDeferredSnapshot()
	{
		DeferredSnapshot snapshot;
		RunTransaction([&snapshot](Transaction&) {
			snapshot.state = s_deferred.state;
			snapshot.id = s_deferred.id;
			snapshot.result = s_deferred.result;
			if (s_deferred.state == DeferredState::Running)
			{
				snapshot.result.return_pc = s_deferred.return_pc;
				snapshot.result.stopped_pc = s_deferred.return_pc;
				snapshot.result.staging_address = s_deferred.stack_address;
				snapshot.result.elapsed_cycles = cpuRegs.cycle - s_deferred.saved_cpu.cycle;
				snapshot.result.stack_restored = false;
			}
		});
		return snapshot;
	}

	void ResetAfterStateLoad()
	{
		s_faulted.store(false, std::memory_order_release);
		s_deferred.state = DeferredState::Idle;
		s_deferred.id = 0;
		s_deferred.result = {};
		s_deferred.request = {};
		s_deferred.rest.clear();
		s_waiting.clear();
	}
} // namespace AVPE::EECallShuttle
