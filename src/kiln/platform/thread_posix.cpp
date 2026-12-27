#include "kiln/platform/thread.h"

#ifdef __linux__
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

namespace kiln {

void lower_thread_priority() {
#ifdef __linux__
    // On Linux, this is for a single thread. If it does not work, nothing is lost.
    const auto thread = static_cast<id_t>(syscall(SYS_gettid));
    static_cast<void>(setpriority(PRIO_PROCESS, thread, 10));
#endif
}

}  // namespace kiln
