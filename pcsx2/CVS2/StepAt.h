// An instruction of the game where the port has work to do. Fork-local.

#pragma once

#include "Memory.h"

#include <algorithm>
#include <array>

namespace CVS2
{
	struct StepAt
	{
		u32 pc;
		// What stands there in the program the step was made for.
		u32 code;
	};

	template <size_t Count>
	bool IsOneOf(const std::array<StepAt, Count>& steps, const u32 pc)
	{
		return std::any_of(steps.begin(), steps.end(), [pc](const StepAt& step) { return step.pc == pc && memRead32(pc) == step.code; });
	}
} // namespace CVS2
