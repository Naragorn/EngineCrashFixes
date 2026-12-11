#include "fixes/FreedListedActor.h"

#include <windows.h>

#include "EntryDetour.h"
#include "LogBudgetLogic.h"
#include "Memory.h"
#include "Types.h"
#include "fixes/FreedListedActorLogic.h"
#include "fixes/GuardedRead.h"

namespace ecf::freed_actor {
namespace {

// thiscall with no argument as __fastcall with a dummy edx; thiscall(list, actor, start) pops two.
using DestructorFn = void(__fastcall*)(UInt32 object, UInt32 edx);
using RemoveFn = bool(__fastcall*)(UInt32 list, UInt32 edx, UInt32 actor, UInt32 start);

Mode g_mode = Mode::Off;
LogFn g_log = nullptr;
DestructorFn g_original = nullptr;
DWORD g_mainThread = 0;
SRWLOCK g_budgetLock = SRWLOCK_INIT;
LogBudget g_budget;
volatile LONG g_cases = 0;

struct RawRead {
	UInt32 operator()(UInt32 address) const { return *reinterpret_cast<const volatile UInt32*>(address); }
};

// The four lists looked through under one exception handler; false when a node could not be read.
bool Holding(UInt32 object, UInt32* mask) {
	__try {
		*mask = ListsHolding(object, RawRead{});
		return true;
	} __except (EXCEPTION_EXECUTE_HANDLER) {
		return false;
	}
}

bool Clearing() {
	UInt32 handler = 0;
	UInt32 flag = 0;
	return TryRead32(kDataHandlerPointer, &handler) && handler != 0 && TryRead32(handler + kClearingOffset, &flag) &&
	       (flag & 0xFF) != 0;
}

bool TakeLine() {
	uint32_t held = 0;
	AcquireSRWLockExclusive(&g_budgetLock);
	const bool write = g_budget.Take(GetTickCount64(), &held);
	ReleaseSRWLockExclusive(&g_budgetLock);
	if (held != 0) {
		g_log("FreedListedActor: %u more line(s) in the minute before, not written (at most %u a minute)", held,
		      g_budget.PerMinute());
	}
	return write;
}

void TakeOut(UInt32 object, UInt32 lists) {
	const auto remove = reinterpret_cast<RemoveFn>(kRemoveReference);
	for (UInt32 i = 0; i < kListCount; ++i) {
		if ((lists & (1u << i)) == 0) {
			continue;
		}
		// Once for each time the list holds it; a list never holds an actor more than a few times.
		for (UInt32 n = 0; n < 8 && remove(kProcessManager + kListOffsets[i], 0, object, 0); ++n) {
		}
	}
}

// In place of MobileObject::~MobileObject's entry: the game's destructor, then the look at the lists.
void __fastcall OnDestroy(UInt32 object, UInt32 /*edx*/) {
	Case c;
	c.object = object;
	// Read before the destructor frees what hangs on the object; the object's own memory outlives it.
	UInt32 base = 0;
	UInt32 process = 0;
	TryRead32(object + kFormFlagsOffset, &c.flags);
	TryRead32(object + kFormIdOffset, &c.refId);
	TryRead32(object + kProcessOffset, &process);
	if (TryRead32(object + kBaseFormOffset, &base) && base != 0) {
		TryRead32(base + kFormIdOffset, &c.baseId);
	}
	c.hadProcess = process != 0;
	g_original(object, 0);
	if (Clearing() || !Holding(object, &c.lists) || c.lists == 0) {
		return;
	}
	c.mode = g_mode;
	c.otherThread = GetCurrentThreadId() != g_mainThread;
	c.number = static_cast<uint32_t>(InterlockedIncrement(&g_cases));
	if (g_mode == Mode::Fix && !c.otherThread) {
		TakeOut(object, c.lists);
	}
	char line[512];
	if (TakeLine() && FormatCase(line, sizeof(line), c) > 0) {
		g_log("%s", line);
	}
}

}  // namespace

bool Install(int mode, uint32_t linesPerMinute, LogFn log) {
	static bool s_done = false;
	if (s_done) {
		return g_original != nullptr;
	}
	s_done = true;
	g_log = log;
	g_mode = ModeOf(mode);
	g_mainThread = GetCurrentThreadId();
	g_budget.SetPerMinute(linesPerMinute);
	if (g_mode == Mode::Off) {
		log("FreedListedActor: off - the game's own code runs");
		return false;
	}
	if (!Verify(kDestructor, kDestructorBytes, sizeof(kDestructorBytes))) {
		char bytes[32];
		DescribeBytes(kDestructor, bytes, sizeof(bytes));
		log("FreedListedActor: refused - the destructor's entry at %08X reads %s, not the game's own bytes "
		    "(another plugin's patch, or another game version); the game's own code runs",
		    kDestructor, bytes);
		return false;
	}
	constexpr UInt32 kTrampolineCapacity = 16;
	auto* trampoline = static_cast<UInt8*>(AllocExecutable(kTrampolineCapacity));
	UInt8 patch[kDisplacedLength];
	if (trampoline == nullptr ||
	    BuildEntryTrampoline(trampoline, kTrampolineCapacity, reinterpret_cast<UInt32>(trampoline), kDestructor,
	                         kDestructorBytes, kDisplacedLength) == 0 ||
	    BuildEntryPatch(patch, sizeof(patch), kDestructor, reinterpret_cast<UInt32>(&OnDestroy), kDisplacedLength) == 0) {
		log("FreedListedActor: refused - the patch's code could not be made; the game's own code runs");
		return false;
	}
	g_original = reinterpret_cast<DestructorFn>(trampoline);
	if (!SafeWrite(kDestructor, patch, sizeof(patch))) {
		g_original = nullptr;
		log("FreedListedActor: refused - could not write the patch; the game's own code runs");
		return false;
	}
	log("FreedListedActor: installed (%s) at %08X - %s; at most %u line(s) a minute",
	    g_mode == Mode::Fix ? "fixed" : "probe", kDestructor,
	    g_mode == Mode::Fix ? "an actor destroyed while a process list still holds it is taken out of the list, and "
	                          "each case is logged"
	                        : "each case is logged and the list left as it is",
	    linesPerMinute);
	return true;
}

}  // namespace ecf::freed_actor
