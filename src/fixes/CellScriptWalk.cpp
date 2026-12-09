#include "fixes/CellScriptWalk.h"

#include <windows.h>

#include "EntryDetour.h"
#include "LogBudgetLogic.h"
#include "Memory.h"
#include "Types.h"
#include "fixes/CellScriptWalkLogic.h"
#include "fixes/GuardedRead.h"

namespace ecf::cell_walk {
namespace {

// thiscall with no argument as __fastcall with a dummy edx; thiscall(lock, cell) pops its one.
using Get3DFn = UInt32(__fastcall*)(UInt32 ref, UInt32 edx);
using FlagFn = bool(__fastcall*)(UInt32 ref, UInt32 edx);
using LockFn = void(__fastcall*)(UInt32 lock, UInt32 edx, UInt32 cell);

Mode g_mode = Mode::Off;
LogFn g_log = nullptr;
bool g_installed = false;
SRWLOCK g_budgetLock = SRWLOCK_INIT;
LogBudget g_budget;
volatile LONG g_cases = 0;
volatile LONG g_harmless = 0;

UInt32 Read32(UInt32 address) {
	return *reinterpret_cast<const UInt32*>(address);
}

bool TakeLine() {
	uint32_t held = 0;
	AcquireSRWLockExclusive(&g_budgetLock);
	const bool write = g_budget.Take(GetTickCount64(), &held);
	ReleaseSRWLockExclusive(&g_budgetLock);
	if (held != 0) {
		g_log("Cell script walk: %u more line(s) in the minute before, not written (at most %u a minute)", held,
		      g_budget.PerMinute());
	}
	return write;
}

// The game's memory and calls behind the logic's port.
struct GamePort {
	void Lock(UInt32 cell) { reinterpret_cast<LockFn>(kLockEnter)(kObjectLock, 0, cell); }
	void Unlock(UInt32 cell) { reinterpret_cast<LockFn>(kLockLeave)(kObjectLock, 0, cell); }
	UInt32 PlayerCell() { return Read32(Read32(kPlayerPointer) + kParentCellOffset); }
	UInt32 Item(UInt32 node) { return Read32(node); }
	UInt32 Next(UInt32 node) { return Read32(node + kNodeNextOffset); }
	bool Has3D(UInt32 ref) { return reinterpret_cast<Get3DFn>(Read32(Read32(ref) + kGet3DSlot))(ref, 0) != 0; }
	UInt32 Flags(UInt32 ref) { return Read32(ref + kFormFlagsOffset); }
	bool IsActor(UInt32 ref) { return reinterpret_cast<FlagFn>(Read32(Read32(ref) + kIsActorSlot))(ref, 0); }
	bool RunScript(UInt32 ref) { return reinterpret_cast<FlagFn>(kRunScript)(ref, 0); }
	bool ReadPair(UInt32 address, UInt32* first, UInt32* second) { return TryReadPair(address, first, second); }

	void Harmless() { InterlockedIncrement(&g_harmless); }

	void Report(UInt32 cell, const Visit& visit, const Recheck& recheck) {
		Case c;
		c.harmless = static_cast<uint32_t>(g_harmless);
		c.number = static_cast<uint32_t>(InterlockedIncrement(&g_cases));
		c.mode = g_mode;
		c.change = recheck.change;
		c.cellId = Read32(cell + kFormIdOffset);
		c.ref = visit.ref;
		TryRead32(visit.ref + kFormIdOffset, &c.refId);  // the reference may be freed by now
		c.node = visit.node;
		c.next = visit.next;
		c.nextNow = recheck.next;
		char line[512];
		if (TakeLine() && FormatCase(line, sizeof(line), c) > 0) {
			g_log("%s", line);
		}
	}
};

// In place of TESObjectCELL::RunScripts: thiscall(cell, bIgnore3D, bIgnoreActors), ret 8. The two
// flags are pushed as dwords and read as bytes, as the game reads them.
bool __fastcall OnRunScripts(UInt32 cell, UInt32 /*edx*/, UInt32 ignore3D, UInt32 ignoreActors) {
	GamePort port;
	return Walk(port, cell, (ignore3D & 0xFF) != 0, (ignoreActors & 0xFF) != 0, g_mode);
}

// The first byte of the function that is not the game's own; the size when all are.
UInt32 FirstDifference() {
	for (UInt32 i = 0; i < sizeof(kRunScriptsBytes); ++i) {
		if (*reinterpret_cast<const UInt8*>(kRunScripts + i) != kRunScriptsBytes[i]) {
			return i;
		}
	}
	return sizeof(kRunScriptsBytes);
}

}  // namespace

bool Install(int mode, uint32_t linesPerMinute, LogFn log) {
	static bool s_done = false;
	if (s_done) {
		return g_installed;
	}
	s_done = true;
	g_log = log;
	g_mode = ModeOf(mode);
	g_budget.SetPerMinute(linesPerMinute);
	if (g_mode == Mode::Off) {
		log("CellScriptWalk: off - the game's own code runs");
		return false;
	}
	const UInt32 difference = FirstDifference();
	if (difference != sizeof(kRunScriptsBytes)) {
		char bytes[32];
		DescribeBytes(kRunScripts + difference, bytes, sizeof(bytes));
		log("CellScriptWalk: refused - the cell's script walk at %08X reads %s at +%X, not the game's own bytes "
		    "(another plugin's patch, or another game version); the game's own code runs",
		    kRunScripts, bytes, difference);
		return false;
	}
	UInt8 patch[kDisplacedLength];
	if (BuildEntryPatch(patch, sizeof(patch), kRunScripts, reinterpret_cast<UInt32>(&OnRunScripts), kDisplacedLength) ==
	        0 ||
	    !SafeWrite(kRunScripts, patch, sizeof(patch))) {
		log("CellScriptWalk: refused - could not write the patch; the game's own code runs");
		return false;
	}
	g_installed = true;
	log("CellScriptWalk: installed (%s) at %08X - %s; at most %u line(s) a minute",
	    g_mode == Mode::Fix ? "fixed" : "probe", kRunScripts,
	    g_mode == Mode::Fix ? "when a script changes its cell's list, the walk goes on at a node that is still the "
	                          "list's, and each case is logged"
	                        : "each case is logged and the walk goes on as the game's",
	    linesPerMinute);
	return true;
}

}  // namespace ecf::cell_walk
