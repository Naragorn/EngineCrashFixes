#include "fixes/TreeListLock.h"

#include <windows.h>

#include "CodeWriter.h"
#include "EntryDetour.h"
#include "LogBudgetLogic.h"
#include "Memory.h"
#include "Types.h"
#include "fixes/TreeListLockLogic.h"

namespace ecf::tree_list {
namespace {

// thiscall as __fastcall with a dummy edx. Each hands the game's eax back untouched.
using WalkFn = UInt32(__cdecl*)(UInt32 message);
using DestructorFn = UInt32(__fastcall*)(UInt32 tree, UInt32 edx);
using PushBackFn = UInt32(__fastcall*)(UInt32 vector, UInt32 edx, UInt32 value);

Mode g_mode = Mode::Off;
LogFn g_log = nullptr;
WalkFn g_walk = nullptr;
DestructorFn g_destructor = nullptr;
DWORD g_mainThread = 0;
CRITICAL_SECTION g_lock;
// Who is at the list and what for. Fix: written under g_lock, read without it for the log only.
volatile LONG g_owner = 0;
volatile LONG g_ownerWhat = 0;
LONG g_depth = 0;
SRWLOCK g_budgetLock = SRWLOCK_INIT;
LogBudget g_budget;
volatile LONG g_cases = 0;
volatile LONG g_addOffMainSeen = 0;

void Report(const Case& c) {
	uint32_t held = 0;
	AcquireSRWLockExclusive(&g_budgetLock);
	const bool write = g_budget.Take(GetTickCount64(), &held);
	ReleaseSRWLockExclusive(&g_budgetLock);
	if (held != 0) {
		g_log("TreeListLock: %u more line(s) in the minute before, not written (at most %u a minute)", held,
		      g_budget.PerMinute());
	}
	char line[384];
	if (write && FormatCase(line, sizeof(line), c) > 0) {
		g_log("%s", line);
	}
}

// One thread's turn at the list. Fix: the lock, taken again freely by the thread that has it (a
// destructor inside a destructor). Probe: only notes who is there. A meeting is written to the log
// after the turn, so no other thread waits for the file.
class Turn {
public:
	explicit Turn(What what) {
		const LONG self = static_cast<LONG>(GetCurrentThreadId());
		if (g_mode == Mode::Fix) {
			if (!TryEnterCriticalSection(&g_lock)) {
				Meet(what, self, g_owner);
				EnterCriticalSection(&g_lock);
			}
			if (g_depth++ == 0) {
				g_ownerWhat = static_cast<LONG>(what);
				g_owner = self;
			}
			return;
		}
		const LONG before = InterlockedCompareExchange(&g_owner, self, 0);
		owns_ = before == 0;
		if (owns_) {
			g_ownerWhat = static_cast<LONG>(what);
		} else if (before != self) {
			Meet(what, self, before);
		}
	}
	~Turn() {
		if (g_mode == Mode::Fix) {
			if (--g_depth == 0) {
				g_owner = 0;
			}
			LeaveCriticalSection(&g_lock);
		} else if (owns_) {
			InterlockedExchange(&g_owner, 0);
		}
		if (met_) {
			Report(case_);
		}
	}
	Turn(const Turn&) = delete;
	Turn& operator=(const Turn&) = delete;

private:
	void Meet(What what, LONG self, LONG other) {
		met_ = true;
		case_.number = static_cast<uint32_t>(InterlockedIncrement(&g_cases));
		case_.thread = static_cast<uint32_t>(self);
		case_.otherThread = static_cast<uint32_t>(other);
		case_.what = what;
		case_.otherWhat = static_cast<What>(g_ownerWhat);
		case_.mainThread = static_cast<DWORD>(self) == g_mainThread;
		case_.mode = g_mode;
	}

	Case case_;
	bool met_ = false;
	bool owns_ = false;
};

UInt32 __cdecl OnWalk(UInt32 message) {
	Turn turn(What::Walk);
	return g_walk(message);
}

UInt32 __fastcall OnDestroy(UInt32 tree, UInt32 /*edx*/) {
	Turn turn(What::Destroy);
	return g_destructor(tree, 0);
}

UInt32 __fastcall OnAdd(UInt32 vector, UInt32 /*edx*/, UInt32 value) {
	const DWORD self = GetCurrentThreadId();
	if (self != g_mainThread && InterlockedExchange(&g_addOffMainSeen, 1) == 0) {
		g_log("TreeListLock: thread %u, not the main thread, adds a tree to the list - the first time this session", self);
	}
	Turn turn(What::Add);
	return reinterpret_cast<PushBackFn>(kPushBack)(vector, 0, value);
}

bool Refuse(const char* what, UInt32 address) {
	char bytes[32];
	DescribeBytes(address, bytes, sizeof(bytes));
	g_log("TreeListLock: refused - %s at %08X reads %s, not the game's own bytes (another plugin's patch, or "
	      "another game version); the game's own code runs",
	      what, address, bytes);
	return false;
}

// The way back into a function whose entry is about to be replaced; null when it could not be made.
void* Trampoline(UInt32 entry, const UInt8* bytes, UInt32 length) {
	constexpr UInt32 kCapacity = 16;
	auto* code = static_cast<UInt8*>(AllocExecutable(kCapacity));
	if (code == nullptr ||
	    BuildEntryTrampoline(code, kCapacity, reinterpret_cast<UInt32>(code), entry, bytes, length) == 0) {
		return nullptr;
	}
	return code;
}

bool WriteEntry(UInt32 entry, UInt32 length, UInt32 replacement) {
	UInt8 patch[8];
	return BuildEntryPatch(patch, sizeof(patch), entry, replacement, length) != 0 && SafeWrite(entry, patch, length);
}

// The three patches, all or none: one that cannot be written takes the ones before it back.
bool Patch() {
	UInt8 call[sizeof(kAddSiteBytes)];
	CodeWriter writer(call, sizeof(call), kAddSite);
	writer.CallRelative(reinterpret_cast<UInt32>(&OnAdd));
	if (writer.Overflowed() || writer.Size() != sizeof(call)) {
		return false;
	}
	if (!WriteEntry(kWalk, kWalkDisplaced, reinterpret_cast<UInt32>(&OnWalk))) {
		return false;
	}
	if (!WriteEntry(kDestructor, kDestructorDisplaced, reinterpret_cast<UInt32>(&OnDestroy))) {
		SafeWrite(kWalk, kWalkBytes, kWalkDisplaced);
		return false;
	}
	if (!SafeWrite(kAddSite, call, sizeof(call))) {
		SafeWrite(kDestructor, kDestructorBytes, kDestructorDisplaced);
		SafeWrite(kWalk, kWalkBytes, kWalkDisplaced);
		return false;
	}
	return true;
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
	g_mode = ModeOf(mode);
	g_mainThread = GetCurrentThreadId();
	g_budget.SetPerMinute(linesPerMinute);
	if (g_mode == Mode::Off) {
		log("TreeListLock: off - the game's own code runs");
		return false;
	}
	if (!Verify(kWalk, kWalkBytes, sizeof(kWalkBytes))) {
		return Refuse("the walk's entry", kWalk);
	}
	if (!Verify(kDestructor, kDestructorBytes, sizeof(kDestructorBytes))) {
		return Refuse("the destructor's entry", kDestructor);
	}
	if (!Verify(kAddSite, kAddSiteBytes, sizeof(kAddSiteBytes))) {
		return Refuse("the constructor's call", kAddSite);
	}
	InitializeCriticalSection(&g_lock);
	g_walk = reinterpret_cast<WalkFn>(Trampoline(kWalk, kWalkBytes, kWalkDisplaced));
	g_destructor = reinterpret_cast<DestructorFn>(Trampoline(kDestructor, kDestructorBytes, kDestructorDisplaced));
	if (g_walk == nullptr || g_destructor == nullptr || !Patch()) {
		log("TreeListLock: refused - the patches could not be made or written; the game's own code runs");
		return false;
	}
	s_installed = true;
	log("TreeListLock: installed (%s) at %08X, %08X and %08X - %s; at most %u line(s) a minute",
	    g_mode == Mode::Fix ? "fixed" : "probe", kWalk, kDestructor, kAddSite,
	    g_mode == Mode::Fix ? "the list of tree models is walked, added to and taken from by one thread at a time; "
	                          "a thread that had to wait is logged"
	                        : "two threads at the list of tree models at once are logged, nothing is changed",
	    linesPerMinute);
	return true;
}

}  // namespace ecf::tree_list
