#include "fixes/GuardedRead.h"

#include <windows.h>

#include "fixes/StaleBlendInterpolatorLogic.h"

namespace ecf {
namespace {

UInt32 Raw(UInt32 address) {
	return *reinterpret_cast<const volatile UInt32*>(address);
}

struct RawRead {
	UInt32 operator()(UInt32 address) const { return Raw(address); }
};

}  // namespace

bool TryRead32(UInt32 address, UInt32* out) {
	__try {
		*out = Raw(address);
		return true;
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

bool TryReadPair(UInt32 address, UInt32* first, UInt32* second) {
	__try {
		*first = Raw(address);
		*second = Raw(address + 4);
		return true;
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

void TryCopyString(UInt32 address, char* out, UInt32 capacity) {
	if (capacity == 0) {
		return;
	}
	out[0] = '\0';
	if (address == 0) {
		return;
	}
	UInt32 n = 0;
	__try {
		const volatile char* text = reinterpret_cast<const volatile char*>(address);
		while (n + 1 < capacity && text[n] != '\0') {
			out[n] = text[n];
			++n;
		}
	} __except (EXCEPTION_EXECUTE_HANDLER) {
	}
	out[n] = '\0';
}

void TryTypeName(UInt32 vtable, char* out, UInt32 capacity) {
	if (capacity == 0) {
		return;
	}
	out[0] = '\0';
	UInt32 locator = 0;
	UInt32 descriptor = 0;
	// The complete object locator before the vtable; its +0x0C the type descriptor, whose name is at +0x08.
	if (vtable < 4 || !TryRead32(vtable - 4, &locator) || locator == 0 || !TryRead32(locator + 0x0C, &descriptor) ||
	    descriptor == 0) {
		return;
	}
	TryCopyString(descriptor + 0x08, out, capacity);
}

namespace stale_blend {

namespace {

struct TryReadFn {
	bool operator()(UInt32 address, UInt32* out) const { return TryRead32(address, out); }
};

// The scan itself under the handler; false when a read faulted.
bool ScanOnce(UInt32 sequence, UInt32 from, ScanResult* r) {
	__try {
		r->count = Raw(sequence + kSequenceCountOffset);
		const UInt32 array = Raw(sequence + kSequenceArrayOffset);
		r->index = NextStale(array, r->count, from, RawRead{});
		return true;
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

}  // namespace

ScanResult ScanGuarded(UInt32 sequence, UInt32 from) {
	ScanResult r{kNone, 0, false, false};
	if (ScanOnce(sequence, from, &r)) {
		return r;
	}
	// A read faulted (rare: a page given back): which one, read by read.
	UInt32 array = 0;
	if (!TryRead32(sequence + kSequenceCountOffset, &r.count) || !TryRead32(sequence + kSequenceArrayOffset, &array)) {
		r.headerFault = true;
		r.index = kNone;
		return r;
	}
	r.index = FaultingItem(array, r.count, from, TryReadFn{});
	r.unreadable = r.index != kNone;
	if (r.index == kNone) {
		// Readable again on the second look: scan once more, its answer taken as it is.
		ScanOnce(sequence, from, &r);
	}
	return r;
}

}  // namespace stale_blend
}  // namespace ecf
