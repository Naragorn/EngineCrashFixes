#pragma once

#include <cstdint>

// [Fixes] SavedTorch: a torch is not taken for the bow when an actor's things are rebuilt
// (SavedTorchLogic.h). Two patched calls in BipedAnim::LoadBipedParts 0x0047BC40 (Oblivion 1.2.0.416).

namespace ecf {

using LogFn = void (*)(const char* format, ...);

namespace saved_torch {

// Mode 1: fixed. 2: the probe - each case logged, the torch left to the game.
bool Install(int mode, uint32_t linesPerMinute, LogFn log);

}  // namespace saved_torch
}  // namespace ecf
