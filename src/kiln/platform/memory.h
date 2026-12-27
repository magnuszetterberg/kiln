#pragma once

#include <cstdint>

namespace kiln {

// How many bytes of main memory the running program uses right now. 0 if unknown.
uint64_t used_memory();

}  // namespace kiln
