// SPDX-FileCopyrightText: 2026 isztld <https://isztld.com/>
// SPDX-FileCopyrightText: 2002-2026 PCSX2 Dev Team
// SPDX-License-Identifier: GPL-3.0+

#pragma once

// ARM64 IOP (R3000A) recompiler — public interface + register-allocation contract.
//
#include "R3000A.h"

#include "arm64/AsmHelpers.h"

#include <cstddef>

// --------------------------------------------------------------------------------------
//  Persistent (callee-saved) host register for hot IOP state
// --------------------------------------------------------------------------------------
// x19 holds &psxRegs while blocks run. The IOP needs no fastmem/vtlb base registers — its loads/stores call the
// iopMem* helpers directly — so unlike the EE we only reserve this one.
#ifndef RESTATEPTR
#define RESTATEPTR vixl::aarch64::x19
#endif

// --------------------------------------------------------------------------------------
//  psxRegs field offsets used by the generators / dispatch tail
// --------------------------------------------------------------------------------------
// GPR is the first member of psxRegisters and GPRRegs is a u32[34] union, so guest
// GPR `n`'s offset is just n*4 (hi == r[32], lo == r[33]).
static constexpr u32 IOP_GPR_OFFSET(u32 n) { return n * 4u; }
static constexpr u32 IOP_HI_OFFSET = IOP_GPR_OFFSET(32);
static constexpr u32 IOP_LO_OFFSET = IOP_GPR_OFFSET(33);

static constexpr u32 IOP_PC_OFFSET = static_cast<u32>(offsetof(psxRegisters, pc));
static constexpr u32 IOP_CODE_OFFSET = static_cast<u32>(offsetof(psxRegisters, code));
static constexpr u32 IOP_CYCLE_OFFSET = static_cast<u32>(offsetof(psxRegisters, cycle));
static constexpr u32 IOP_NEXTEVENTCYCLE_OFFSET = static_cast<u32>(offsetof(psxRegisters, iopNextEventCycle));
static constexpr u32 IOP_CYCLEEE_OFFSET = static_cast<u32>(offsetof(psxRegisters, iopCycleEE));
