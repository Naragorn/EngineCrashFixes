#pragma once

#include <cstdint>

// [Fixes] TreeListLock: SpeedTree's list of all tree models is read and changed by one thread at a
// time (TreeListLockLogic.h for what the game does and the crash it ends in). Two entry detours -
// CSpeedTreeRT::NotifyAllTreesOfEvent 0x0078C4D0 and CSpeedTreeRT::~CSpeedTreeRT 0x0078C9B0 - and
// one call site, the constructor's push_back at 0x0078D8DD (Oblivion 1.2.0.416). The game's own
// code runs unchanged inside the lock.

namespace ecf {

using LogFn = void (*)(const char* format, ...);

namespace tree_list {

// Installs the three patches once, all or none, in mode 1 (fixed) or 2 (the probe: no lock, every
// meeting of two threads at the list logged), and writes the line that says so - or refused and
// why. At most linesPerMinute lines a minute (0: none). Must be called on the game's main thread.
bool Install(int mode, uint32_t linesPerMinute, LogFn log);

}  // namespace tree_list
}  // namespace ecf
