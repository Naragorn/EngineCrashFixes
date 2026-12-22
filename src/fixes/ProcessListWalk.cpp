#include "fixes/ProcessListWalk.h"

#include <intrin.h>
#include <windows.h>

#include "CallSite.h"
#include "EntryDetour.h"
#include "LogBudgetLogic.h"
#include "Memory.h"
#include "Types.h"
#include "fixes/GuardedRead.h"
#include "fixes/ProcessListWalkLogic.h"
#ifdef ECF_LIST_WALK_STRESS
#include "../../tests/harness/ListWalkStress.h"
#endif

namespace ecf::list_walk {
namespace {

// thiscall as __fastcall with a dummy edx.
using WalkFn = UInt32(__fastcall*)(UInt32 lists, UInt32 edx, UInt32 delta, UInt32 sleeping);
using RemoveFn = void(__fastcall*)(UInt32 node, UInt32 edx, UInt32 item);
using FreeFn = void(__cdecl*)(UInt32 block);
using RemoveReferenceFn = UInt32(__fastcall*)(UInt32 list, UInt32 edx, UInt32 actor, UInt32 start);
using AddReferenceFn = UInt32(__fastcall*)(UInt32 list, UInt32 edx, UInt32 actor, UInt32 after, UInt32 insert,
                                           UInt32 insertActor);

constexpr UInt32 kFormIdOffset = 0x0C;
constexpr UInt32 kTebStackBase = 0x04;  // the thread block's StackBase: the first address above the stack
constexpr UInt32 kTextStart = 0x00401000;
constexpr UInt32 kTextEnd = 0x00A27C39;

struct GameMemory {
	UInt32 Read(UInt32 address) const { return *reinterpret_cast<const volatile UInt32*>(address); }
	void Write(UInt32 address, UInt32 value) const { *reinterpret_cast<volatile UInt32*>(address) = value; }
};

Mode g_mode = Mode::Off;
LogFn g_log = nullptr;
WalkFn g_walk[kWalkCount] = {};
RemoveReferenceFn g_remove = nullptr;
AddReferenceFn g_add = nullptr;
SRWLOCK g_budgetLock = SRWLOCK_INIT;
LogBudget g_budget;
volatile LONG g_cases = 0;

DWORD g_mainThread = 0;
// Whether the main thread is in a walk: its own thread's answer is certain, another's a snapshot for the log.
volatile LONG g_walking = 0;
UInt32 g_depth = 0;
UInt32 g_which = 0;
UInt32 g_walkStack = 0;
SRWLOCK g_keptLock = SRWLOCK_INIT;
Kept<4096> g_kept;
CRITICAL_SECTION g_turn;
volatile LONG g_noTurn = 0;

void GameFree(UInt32 block) { reinterpret_cast<FreeFn>(kFree)(block); }

bool IsReturnAddress(UInt32 value) {
	if (value < kTextStart + 7 || value >= kTextEnd) {
		return false;
	}
	const auto* code = reinterpret_cast<const UInt8*>(value);
	return code[-5] == kCallOpcode || code[-2] == 0xFF || code[-3] == 0xFF || code[-6] == 0xFF;
}

void Report(UInt32 item, UInt32 node, UInt32 stack, bool otherThread) {
	Case c;
	c.number = static_cast<uint32_t>(InterlockedIncrement(&g_cases));
	c.mode = g_mode;
	c.walk = kWalks[g_which].name;
	c.node = node;
	c.otherThread = otherThread;
	TryRead32(item + kFormIdOffset, &c.refId);
	uint32_t held = 0;
	AcquireSRWLockExclusive(&g_budgetLock);
	const bool write = g_budget.Take(GetTickCount64(), &held);
	ReleaseSRWLockExclusive(&g_budgetLock);
	if (held != 0) {
		g_log("ProcessListWalk: %u more line(s) in the minute before, not written (at most %u a minute)", held,
		      g_budget.PerMinute());
	}
	if (!write) {
		return;
	}
	const UInt32 end = otherThread ? ScanEnd(stack, 0x400, __readfsdword(kTebStackBase)) : g_walkStack + 4;
	for (UInt32 at = stack; at < end && c.callerCount < kMostCallers; at += 4) {
		UInt32 value = 0;
		if (!TryRead32(at, &value)) {
			break;
		}
		if (IsReturnAddress(value)) {
			c.callers[c.callerCount++] = value;
		}
	}
	char line[512];
	if (FormatCase(line, sizeof(line), c) > 0) {
		g_log("%s", line);
	}
}

// A node about to be freed: a case during a walk is logged; true when it is to be kept.
bool Keep(UInt32 item, UInt32 node, UInt32 stack) {
	Removal r;
	r.mainThread = GetCurrentThreadId() == g_mainThread;
	r.walking = g_walking != 0;
	if (r.walking) {
		GameMemory memory;
		if (!r.mainThread || OnStack(node, stack, g_walkStack, memory)) {
			Report(item, node, stack, !r.mainThread);
		}
	}
	return KeepNode(g_mode, r);
}

void PutAside(UInt32 node) {
	GameMemory memory;
	AcquireSRWLockExclusive(&g_keptLock);
	g_kept.Put(node, GetCurrentThreadId() == g_mainThread, memory);
	ReleaseSRWLockExclusive(&g_keptLock);
}

void ReleaseKept() {
	AcquireSRWLockExclusive(&g_keptLock);
	g_kept.Release(&GameFree);
	ReleaseSRWLockExclusive(&g_keptLock);
}

// In place of RemoveReference's call of BSSimpleList::Remove on the node before the actor's.
void __fastcall OnUnlink(UInt32 before, UInt32 /*edx*/, UInt32 item) {
	GameMemory memory;
	const UInt32 node = memory.Read(before + kNodeNextOffset);
	const UInt32 stack = reinterpret_cast<UInt32>(_AddressOfReturnAddress());
#ifdef ECF_LIST_WALK_STRESS
	const stress::Meeting meeting(node, GetCurrentThreadId() == g_mainThread);
#endif
	if (node != 0 && Keep(item, node, stack) && UnlinkAfter(before, item, memory) != 0) {
		PutAside(node);
		return;
	}
	reinterpret_cast<RemoveFn>(kListRemove)(before, 0, item);
}

// In place of RemoveReference's free of the second node, whose content is in the first already.
void __cdecl OnFree(UInt32 node) {
	const UInt32 stack = reinterpret_cast<UInt32>(_AddressOfReturnAddress());
	// The actor's argument: behind the block pushed for this call and RemoveReference's three registers and return.
	const UInt32 item = *reinterpret_cast<const UInt32*>(stack + 4 + 4 + 3 * 4 + 4);
	// The stack is looked through from behind the block pushed for this call: that one is always there.
	if (Keep(item, node, stack + 8)) {
		PutAside(node);
		return;
	}
	GameFree(node);
}

// One thread's turn at changing a list; a wait that ends without it is logged and the change made all the same.
class Turn {
public:
	Turn() {
		if (g_mode != Mode::Fix) {
			return;
		}
		m_has = TryEnterCriticalSection(&g_turn) != 0;
		if (m_has) {
			return;
		}
		const ULONGLONG start = GetTickCount64();
		do {
			Sleep(0);
			m_has = TryEnterCriticalSection(&g_turn) != 0;
		} while (!m_has && GetTickCount64() - start <= kMostWaitMs);
		if (!m_has && InterlockedIncrement(&g_noTurn) == 1) {
			g_log("ProcessListWalk: a thread waited %u ms for its turn at a list and went on without it - logged once",
			      kMostWaitMs);
		}
	}
	~Turn() {
		if (m_has) {
			LeaveCriticalSection(&g_turn);
		}
	}
	Turn(const Turn&) = delete;
	Turn& operator=(const Turn&) = delete;

private:
	bool m_has = false;
};

UInt32 __fastcall OnRemove(UInt32 list, UInt32 /*edx*/, UInt32 actor, UInt32 start) {
	const Turn turn;
	return g_remove(list, 0, actor, start);
}

UInt32 __fastcall OnAdd(UInt32 list, UInt32 /*edx*/, UInt32 actor, UInt32 after, UInt32 insert, UInt32 insertActor) {
	const Turn turn;
	return g_add(list, 0, actor, after, insert, insertActor);
}

template <UInt32 Which>
UInt32 __fastcall OnWalk(UInt32 lists, UInt32 /*edx*/, UInt32 delta, UInt32 sleeping) {
	const UInt32 outerWhich = g_which;
	if (g_depth++ == 0) {
		g_mainThread = GetCurrentThreadId();
		g_walkStack = reinterpret_cast<UInt32>(_AddressOfReturnAddress());
		InterlockedExchange(&g_walking, 1);
	}
	g_which = Which;
	const UInt32 result = g_walk[Which](lists, 0, delta, sleeping);
	g_which = outerWhich;
	if (--g_depth == 0) {
		InterlockedExchange(&g_walking, 0);
		ReleaseKept();
	}
	return result;
}

bool Refuse(UInt32 address) {
	char bytes[32];
	DescribeBytes(address, bytes, sizeof(bytes));
	g_log("ProcessListWalk: refused - %08X reads %s, not the game's own bytes (another plugin's patch, or another game "
	      "version); the game's own code runs",
	      address, bytes);
	return false;
}

void* Trampoline(UInt32 entry, const UInt8* bytes, UInt32 length) {
	constexpr UInt32 kCapacity = 16;
	auto* code = static_cast<UInt8*>(AllocExecutable(kCapacity));
	if (code == nullptr ||
	    BuildEntryTrampoline(code, kCapacity, reinterpret_cast<UInt32>(code), entry, bytes, length) == 0) {
		return nullptr;
	}
	return code;
}

bool MakeTrampolines() {
	for (UInt32 i = 0; i < kWalkCount; ++i) {
		g_walk[i] = reinterpret_cast<WalkFn>(Trampoline(kWalks[i].entry, kWalks[i].bytes, sizeof(kWalks[i].bytes)));
		if (g_walk[i] == nullptr) {
			return false;
		}
	}
	g_remove = reinterpret_cast<RemoveReferenceFn>(Trampoline(kRemoveEntry, kRemoveBytes, sizeof(kRemoveBytes)));
	g_add = reinterpret_cast<AddReferenceFn>(Trampoline(kAddEntry, kAddBytes, sizeof(kAddBytes)));
	return g_remove != nullptr && g_add != nullptr;
}

bool WriteEntry(UInt32 entry, UInt32 length, UInt32 replacement) {
	UInt8 patch[8];
	return BuildEntryPatch(patch, sizeof(patch), entry, replacement, length) != 0 && SafeWrite(entry, patch, length);
}

bool WriteCall(UInt32 site, UInt32 target) {
	UInt8 call[5];
	BuildRelative(call, kCallOpcode, site, target);
	return SafeWrite(site, call, sizeof(call));
}

// The walks first: a node is only ever put aside once a walk's end gives it back.
bool WriteAll() {
	const WalkFn walks[] = {&OnWalk<0>, &OnWalk<1>, &OnWalk<2>};
	for (UInt32 i = 0; i < kWalkCount; ++i) {
		if (!WriteEntry(kWalks[i].entry, sizeof(kWalks[i].bytes), reinterpret_cast<UInt32>(walks[i]))) {
			return false;
		}
	}
	return WriteEntry(kRemoveEntry, sizeof(kRemoveBytes), reinterpret_cast<UInt32>(&OnRemove)) &&
	       WriteEntry(kAddEntry, sizeof(kAddBytes), reinterpret_cast<UInt32>(&OnAdd)) &&
	       WriteCall(kUnlinkCall, reinterpret_cast<UInt32>(&OnUnlink)) &&
	       WriteCall(kFreeCall, reinterpret_cast<UInt32>(&OnFree));
}

}  // namespace

bool Install(int mode, uint32_t linesPerMinute, LogFn log) {
	static bool s_done = false;
	static bool s_installed = false;
	if (s_done) {
		return s_installed;
	}
	s_done = true;
	g_log = log;
	g_mainThread = GetCurrentThreadId();
	g_mode = ModeOf(mode);
	g_budget.SetPerMinute(linesPerMinute);
	if (g_mode == Mode::Off) {
		log("ProcessListWalk: off - the game's own code runs");
		return false;
	}
	for (const WalkSite& site : kWalks) {
		if (!Verify(site.entry, site.bytes, sizeof(site.bytes))) {
			return Refuse(site.entry);
		}
	}
	if (!Verify(kRemoveEntry, kRemoveBytes, sizeof(kRemoveBytes))) {
		return Refuse(kRemoveEntry);
	}
	if (!Verify(kAddEntry, kAddBytes, sizeof(kAddBytes))) {
		return Refuse(kAddEntry);
	}
	if (!Verify(kUnlinkCall, kUnlinkCallBytes, sizeof(kUnlinkCallBytes))) {
		return Refuse(kUnlinkCall);
	}
	if (!Verify(kFreeCall, kFreeCallBytes, sizeof(kFreeCallBytes))) {
		return Refuse(kFreeCall);
	}
	InitializeCriticalSection(&g_turn);
	if (!MakeTrampolines() || !WriteAll()) {
		log("ProcessListWalk: refused - the patch could not be made or written");
		return false;
	}
	s_installed = true;
#ifdef ECF_LIST_WALK_STRESS
	stress::Install(log);
#endif
	log("ProcessListWalk: installed (%s) at %08X, %08X and %08X - %s; at most %u line(s) a minute",
	    g_mode == Mode::Fix ? "fixed" : "probe", kWalks[0].entry, kWalks[1].entry, kWalks[2].entry,
	    g_mode == Mode::Fix ? "a list node taken out by another thread or during a walk is freed after a "
	                          "walk, two threads take turns at the lists, and each case is logged"
	                        : "each case is logged and nothing changed",
	    linesPerMinute);
	return true;
}

}  // namespace ecf::list_walk
