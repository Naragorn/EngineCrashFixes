#pragma once

#include <cstdint>

// [Fixes] DeletionQueue: the queue of models that made a moving sound is emptied while the game runs
// and before the physics shuts down (DeletionQueueLogic.h). Two redirected calls, at 0x0040D8D8 and
// 0x00446961 (Oblivion 1.2.0.416).

namespace ecf {

using LogFn = void (*)(const char* format, ...);

namespace deletion_queue {

// Mode 1: fixed. 2: the probe - the queue's length is logged as it grows, nothing taken out.
bool Install(int mode, uint32_t linesPerMinute, LogFn log);

}  // namespace deletion_queue
}  // namespace ecf
