#pragma once

#include <cstdint>

// [Fixes] ProcessListWalk - see ProcessListWalkLogic.h.

namespace ecf::list_walk {

using LogFn = void (*)(const char* format, ...);

// mode: 0 off, 1 fix, 2 probe. False when it is off or was refused; the game's own code runs then.
bool Install(int mode, uint32_t linesPerMinute, LogFn log);

}  // namespace ecf::list_walk
