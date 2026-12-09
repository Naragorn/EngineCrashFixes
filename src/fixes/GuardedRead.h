#pragma once

#include "Types.h"

// Reads of the game's memory that may meet a freed or decommitted page: a fault is caught (structured
// exception handling) and answered as "cannot be read", never passed on. For probes that look at memory
// the game itself is about to misuse.

namespace ecf {

// The dword at address into *out; false when it cannot be read.
bool TryRead32(UInt32 address, UInt32* out);

// The two dwords at address and address + 4, under one handler; false when either cannot be read.
bool TryReadPair(UInt32 address, UInt32* first, UInt32* second);

// The text at address into out (at most capacity - 1 characters, always ended); out is "" when the
// address is 0 or cannot be read.
void TryCopyString(UInt32 address, char* out, UInt32 capacity);

// The MSVC type name of the object whose vtable this is (".?AVNiNode@@"), read through the complete
// object locator just before the vtable; "" when anything on the way cannot be read.
void TryTypeName(UInt32 vtable, char* out, UInt32 capacity);

namespace stale_blend {

struct ScanResult {
	UInt32 index;      // the stale item, kNone when none
	UInt32 count;      // the sequence's item count as read
	bool unreadable;   // the item at index faulted on read (its blend pointer or its block)
	bool headerFault;  // the sequence's count or array could not be read; index is kNone
};

// StaleBlendInterpolatorLogic.h NextStale over the sequence's items from `from` on, with the
// sequence's count and array read first - all under one exception handler.
ScanResult ScanGuarded(UInt32 sequence, UInt32 from);

}  // namespace stale_blend
}  // namespace ecf
