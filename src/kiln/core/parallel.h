#pragma once

#include <cstddef>
#include <functional>

namespace kiln {

// Calls work with every number below count, on all cores of the computer, and returns when all are
// done. The order is not known. Within work, it does everything on the core that it is on.
void parallel_for(size_t count, const std::function<void(size_t)>& work);

}  // namespace kiln
