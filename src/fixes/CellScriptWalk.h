#pragma once

#include <cstdint>

// [Fixes] CellScriptWalk: a cell's walk over its references' scripts goes on safely when a script
// takes a reference out of the cell (CellScriptWalkLogic.h for what the game does and why it
// crashes at 0x004CB90A). One entry detour on TESObjectCELL::RunScripts 0x004CB8C0 (Oblivion
// 1.2.0.416); the replacement is the whole walk, the game's own is not called any more.

namespace ecf {

using LogFn = void (*)(const char* format, ...);

namespace cell_walk {

// Installs the detour once, in mode 1 (fixed) or 2 (the probe: every case logged, the walk left as
// the game's), and writes the line that says so - or refused and why: one of the function's bytes
// is not the game's own (another plugin's patch, or another version). At most linesPerMinute
// lines a minute (0: none).
bool Install(int mode, uint32_t linesPerMinute, LogFn log);

}  // namespace cell_walk
}  // namespace ecf
