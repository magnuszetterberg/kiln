#ifdef __APPLE__
#include <mach/mach.h>
#else
#include <unistd.h>

#include <fstream>
#endif

#include "kiln/platform/memory.h"

namespace kiln {

uint64_t used_memory() {
#ifdef __APPLE__
    mach_task_basic_info info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    const kern_return_t result = task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                                           reinterpret_cast<task_info_t>(&info), &count);
    return result == KERN_SUCCESS ? info.resident_size : 0;
#else
    // In pages: everything that is reserved, then what is really in memory.
    std::ifstream file("/proc/self/statm");
    uint64_t reserved = 0;
    uint64_t resident = 0;
    if (!(file >> reserved >> resident)) return 0;
    return resident * static_cast<uint64_t>(sysconf(_SC_PAGESIZE));
#endif
}

}  // namespace kiln
