// Which threads go before which. Fork-local.

#include "AVPE/BackgroundThread.h"

#if defined(_WIN32)
#include "common/RedtapeWindows.h"
#elif defined(__linux__)
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#elif defined(__APPLE__)
#include <pthread.h>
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
#elif defined(__APPLE__)
		// macOS keeps such a thread off the fast cores where it can.
		pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#endif
	}

	void StepForward()
	{
#if defined(__APPLE__)
		// A thread that says nothing has the class of ordinary work.
		pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE, 0);
#endif
	}
} // namespace AVPE
