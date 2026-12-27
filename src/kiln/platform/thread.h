#pragma once

namespace kiln {

// Lets other threads go before this one when there are not enough cores.
void lower_thread_priority();

}  // namespace kiln
