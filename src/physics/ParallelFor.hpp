#pragma once

#include <functional>

namespace gravity {

// Calls work(first, last) on ranges of at most `grain` that together cover 0..count once, on up to maxThreads
// threads (0 = every core) including this one. Returns when all are done. `work` must not throw.
void ParallelFor(int count, int grain, int maxThreads, const std::function<void(int, int)>& work);

}
