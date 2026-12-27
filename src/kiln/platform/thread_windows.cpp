#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "kiln/platform/thread.h"

namespace kiln {

void lower_thread_priority() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
}

}  // namespace kiln
