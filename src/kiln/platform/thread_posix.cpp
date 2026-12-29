#include "kiln/platform/thread.h"

#ifdef __linux__
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#elif defined(__APPLE__)
#include <pthread.h>
#endif

namespace kiln {

void lower_thread_priority() {
#ifdef __linux__
    // On Linux, this is for a single thread. If it does not work, nothing is lost.
    const auto thread = static_cast<id_t>(syscall(SYS_gettid));
    static_cast<void>(setpriority(PRIO_PROCESS, thread, 10));
#elif defined(__APPLE__)
    static_cast<void>(pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0));
#endif
}

}  // namespace kiln
