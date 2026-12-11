#pragma once

#include <cstdint>

// [Fixes] FreedListedActor: an actor destroyed while a process list still holds it is taken out of
// that list (FreedListedActorLogic.h for what the game does and the crash it ends in). One entry
// detour on MobileObject::~MobileObject 0x00659F90 (Oblivion 1.2.0.416); the game's destructor runs
// first, unchanged.

namespace ecf {

using LogFn = void (*)(const char* format, ...);

namespace freed_actor {

// Installs the detour once, in mode 1 (fixed) or 2 (the probe: every case logged, the list left as
// it is), and writes the line that says so - or refused and why. At most linesPerMinute lines a
// minute (0: none). Must be called on the game's main thread: cases on other threads are only logged.
bool Install(int mode, uint32_t linesPerMinute, LogFn log);

}  // namespace freed_actor
}  // namespace ecf
