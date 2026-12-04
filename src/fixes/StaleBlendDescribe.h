#pragma once

#include "Types.h"
#include "fixes/GuardedRead.h"
#include "fixes/StaleBlendInterpolatorLogic.h"

namespace ecf::stale_blend {

// Everything a stale item's log line tells, read from the sequence and the objects it points at with
// guarded reads only (the memory is the game's, about to be misused): the sequence's name and state, its
// manager and the manager's model, the item, what its blend interpolator's block reads now, the item's
// controller, the node it drives and whether that node lies in the manager's model, the interpolator
// the controller holds now, and the verdict. `scan` is ScanGuarded's answer for an item it found.
void Describe(UInt32 sequence, const ScanResult& scan, Case& c);

}  // namespace ecf::stale_blend
