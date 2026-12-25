// Work that must never take time from the game. Fork-local.

#include "AVPE/BackgroundThread.h"

#if defined(_WIN32)
#include "common/RedtapeWindows.h"
#elif defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace AVPE
{
	void StepBack()
	{
#if defined(_WIN32)
		SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);
#elif defined(__linux__)
		constexpr int Nicest = 19;
		setpriority(PRIO_PROCESS, static_cast<id_t>(syscall(SYS_gettid)), Nicest);
#endif
	}
} // namespace AVPE
