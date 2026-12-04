#pragma once

#include <cstdint>

// [Fixes] StaleBlendInterpolator: a probe, no fix yet. At the entry of NiControllerSequence::
// SetInterpsWeightAndTime 0x006C6DC0 (Oblivion 1.2.0.416) every interp array item whose blend
// interpolator no longer carries a NiBlend*Interpolator vtable is logged, with what its controller says
// about who freed it; then the original runs as before (StaleBlendInterpolatorLogic.h for the crash at
// 0x006C6E0E and what is read).

namespace ecf {

using LogFn = void (*)(const char* format, ...);

namespace stale_blend {

// Installs the entry detour once for mode 2 (the probe) - mode 1 asks for a fix that does not exist
// yet and runs the probe too - and writes the line that says so, or refused and why: the entry's bytes
// are not the game's own (another plugin's patch, or another version), or the system refused memory.
// At most linesPerMinute lines a minute (0: none).
bool Install(int mode, uint32_t linesPerMinute, LogFn log);

}  // namespace stale_blend
}  // namespace ecf
