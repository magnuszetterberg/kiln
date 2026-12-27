#include "kiln/platform/memory.h"

// windows.h must come before psapi.h.
#include <windows.h>

#include <psapi.h>

namespace kiln {

uint64_t used_memory() {
    PROCESS_MEMORY_COUNTERS counters{};
    if (!GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) return 0;
    return counters.WorkingSetSize;
}

}  // namespace kiln
