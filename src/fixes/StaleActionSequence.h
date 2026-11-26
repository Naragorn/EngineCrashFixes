#pragma once

#include <cstdint>

// [Fixes] StaleActionSequence: an actor's current action is reset when the animations that play it
// are freed (StaleActionSequenceLogic.h for what the game does and why it crashes at 0x005F4406).
// One entry detour on MiddleHighProcess::SetAnimData 0x0064FFF0 (Oblivion 1.2.0.416).

namespace ecf {

using LogFn = void (*)(const char* format, ...);

namespace stale_action {

// Installs the detour once, in mode 1 (fixed) or 2 (the probe: every case logged, nothing changed),
// and writes the line that says so - or refused and why: the entry's bytes are not the game's own
// (another plugin's patch, or another version), or the system refused memory. At most
// linesPerMinute lines a minute (0: none). With trace ([Diagnostics] StaleActionSequenceTrace),
// every change of a HighProcess's animation data gets a line too, whatever its action held.
bool Install(int mode, uint32_t linesPerMinute, bool trace, LogFn log);

}  // namespace stale_action
}  // namespace ecf
