#include "fixes/StaleActionSequence.h"

#include <windows.h>

#include "EntryDetour.h"
#include "LogBudgetLogic.h"
#include "Memory.h"
#include "Types.h"
#include "fixes/SetAnimDataStub.h"
#include "fixes/StaleActionSequenceLogic.h"

namespace ecf::stale_action {
namespace {

// SetAnimData: thiscall(process, data), ret 4. __fastcall with a dummy edx mirrors it: the process in
// ecx, the data on the stack, the callee pops it.
using SetAnimDataFn = void(__fastcall*)(UInt32 process, UInt32 edx, UInt32 data);
// SetCurrentAction, slot +0x2D8: thiscall(process, action, sequence), ret 8. The action is a 16-bit
// value pushed as 32 bits (the engine's reset pushes -1).
using SetCurrentActionFn = void(__fastcall*)(UInt32 process, UInt32 edx, UInt32 action, UInt32 sequence);

Mode g_mode = Mode::Off;
bool g_trace = false;  // [Diagnostics] StaleActionSequenceTrace
LogFn g_log = nullptr;
SetAnimDataFn g_original = nullptr;
SRWLOCK g_budgetLock = SRWLOCK_INIT;
LogBudget g_budget;
volatile LONG g_cases = 0;

UInt32 Read32(UInt32 address) {
	return *reinterpret_cast<const UInt32*>(address);
}

// Whether the sequence is one of the data's own (its five slots, its manager's list). The data is
// alive here: the old one before the original frees it, the new one as its caller hands it over.
bool OwnedBy(UInt32 data, UInt32 sequence) {
	if (data == 0) {
		return false;
	}
	uint32_t slots[kDataSlotCount];
	for (UInt32 i = 0; i < kDataSlotCount; ++i) {
		slots[i] = Read32(data + kDataSlotsOffset + 4 * i);
	}
	const UInt32 manager = Read32(data + kDataManagerOffset);
	const UInt32 list = manager != 0 ? Read32(manager + kManagerListOffset) : 0;
	const UInt32 count = list != 0 ? Read32(manager + kManagerCountOffset) : 0;
	return Owns(slots, reinterpret_cast<const uint32_t*>(list), count, sequence);
}

bool OwnedByFirstPerson(UInt32 process, UInt32 sequence) {
	const UInt32 player = Read32(kPlayerPointer);
	if (player == 0 || Read32(player + kRefProcessOffset) != process) {
		return false;
	}
	return OwnedBy(Read32(player + kPlayerFirstPersonDataOffset), sequence);
}

// The reference whose process this is, for the two callers that hold it in a register - and only
// while the bytes before their call are still the game's own. 0 when not known.
UInt32 RefOf(UInt32 returnAddress, UInt32 callerEsi, UInt32 callerEbp, UInt32 process) {
	const CallerSite* site = CallerAt(returnAddress);
	if (site == nullptr || !Verify(site->windowStart, site->window, site->windowLength)) {
		return 0;
	}
	const UInt32 ref = site->reg == RefRegister::Esi ? callerEsi : callerEbp;
	return ref != 0 && Read32(ref + kRefProcessOffset) == process ? ref : 0;
}

// The sequence's group code; read only while the sequence is alive.
int GroupOf(UInt32 sequence) {
	const UInt32 group = Read32(sequence + kSequenceGroupOffset);
	return group != 0 ? *reinterpret_cast<const UInt8*>(group + kGroupCodeOffset) : -1;
}

// Whether a line may be written now (the budget per minute), saying first how many the minute before
// left out.
bool TakeLine() {
	uint32_t held = 0;
	AcquireSRWLockExclusive(&g_budgetLock);
	const bool write = g_budget.Take(GetTickCount64(), &held);
	ReleaseSRWLockExclusive(&g_budgetLock);
	if (held != 0) {
		g_log("Stale action sequence: %u more line(s) in the minute before, not written (at most %u a minute)", held,
		      g_budget.PerMinute());
	}
	return write;
}

void Report(const Case& c) {
	char line[640];
	if (TakeLine() && FormatCase(line, sizeof(line), c) > 0) {
		g_log("%s", line);
	}
}

void Trace(const Case& c) {
	char line[640];
	if (TakeLine() && FormatTrace(line, sizeof(line), c) > 0) {
		g_log("%s", line);
	}
}

// Called by the capture stub in place of SetAnimData (SetAnimDataStub.h); calls the original itself.
void __cdecl OnSetAnimData(UInt32 process, UInt32 newData, UInt32 returnAddress, UInt32 callerEsi,
                           UInt32 callerEbp) {
	const UInt32 oldData = Read32(process + kProcessAnimDataOffset);
	if (Read32(process) != kHighProcessVtable || oldData == newData) {
		g_original(process, 0, newData);
		return;
	}
	Facts f;
	f.highProcess = true;
	f.oldData = oldData;
	f.newData = newData;
	f.sequence = Read32(process + kSequenceOffset);
	if (f.sequence >= kLoadIndexCeiling) {
		f.ownedByOld = OwnedBy(oldData, f.sequence);
		f.ownedByNew = OwnedBy(newData, f.sequence);
		f.ownedByFirstPerson = OwnedByFirstPerson(process, f.sequence);
	}
	const Verdict verdict = Judge(f);
	const Act act = ActFor(g_mode, verdict);
	if (act == Act::Leave && !g_trace) {
		g_original(process, 0, newData);
		return;
	}
	// Read while everything is still there: the action, and the group of a sequence the old or the
	// new data holds. A sequence freed before this call is never read.
	Case c;
	c.act = act;
	c.verdict = verdict;
	c.caller = returnAddress;
	c.oldData = oldData;
	c.newData = newData;
	c.action = *reinterpret_cast<const SInt16*>(process + kActionOffset);
	c.sequence = f.sequence;
	const bool alive = f.ownedByOld || f.ownedByNew || f.ownedByFirstPerson;
	c.group = alive ? GroupOf(f.sequence) : -1;
	const UInt32 ref = RefOf(returnAddress, callerEsi, callerEbp, process);
	if (ref != 0) {
		c.refKnown = true;
		c.refId = Read32(ref + kFormIdOffset);
		const UInt32 base = Read32(ref + kRefBaseFormOffset);
		c.baseId = base != 0 ? Read32(base + kFormIdOffset) : 0;
	}
	if (g_trace) {
		Trace(c);
	}
	if (act == Act::Leave) {
		g_original(process, 0, newData);
		return;
	}
	if (act == Act::Reset) {
		// The engine's own reset (0x005F8523): SetCurrentAction(-1, none) through the process's table.
		const auto setAction = reinterpret_cast<SetCurrentActionFn>(Read32(Read32(process) + kSetCurrentActionSlot));
		setAction(process, 0, 0xFFFFFFFFu, 0);
	}
	g_original(process, 0, newData);
	c.after = Read32(process + kSequenceOffset);
	c.number = static_cast<uint32_t>(InterlockedIncrement(&g_cases));
	Report(c);
}

const char* CallerState(const CallerSite& site) {
	return Verify(site.windowStart, site.window, site.windowLength) ? "as the game has it" : "changed by another plugin";
}

}  // namespace

bool Install(int mode, uint32_t linesPerMinute, bool trace, LogFn log) {
	static bool s_done = false;
	if (s_done) {
		return g_original != nullptr;
	}
	s_done = true;
	g_log = log;
	g_mode = ModeOf(mode);
	g_trace = trace;
	g_budget.SetPerMinute(linesPerMinute);
	if (g_mode == Mode::Off) {
		log("StaleActionSequence: off - the game's own code runs");
		return false;
	}
	if (!Verify(kSetAnimData, kSetAnimDataBytes, sizeof(kSetAnimDataBytes))) {
		char bytes[32];
		DescribeBytes(kSetAnimData, bytes, sizeof(bytes));
		log("StaleActionSequence: refused - SetAnimData's entry at %08X reads %s, not the game's own bytes "
		    "(another plugin's patch, or another game version); the game's own code runs",
		    kSetAnimData, bytes);
		return false;
	}
	constexpr UInt32 kTrampolineCapacity = 16;
	constexpr UInt32 kStubCapacity = 32;
	auto* code = static_cast<UInt8*>(AllocExecutable(kTrampolineCapacity + kStubCapacity));
	if (code == nullptr) {
		log("StaleActionSequence: refused - no executable memory; the game's own code runs");
		return false;
	}
	UInt8* const trampoline = code;
	UInt8* const stub = code + kTrampolineCapacity;
	UInt8 patch[kDisplacedLength];
	if (BuildEntryTrampoline(trampoline, kTrampolineCapacity, reinterpret_cast<UInt32>(trampoline), kSetAnimData,
	                         kSetAnimDataBytes, kDisplacedLength) == 0 ||
	    BuildCaptureStub(stub, kStubCapacity, reinterpret_cast<UInt32>(stub), reinterpret_cast<UInt32>(&OnSetAnimData)) ==
	        0 ||
	    BuildEntryPatch(patch, sizeof(patch), kSetAnimData, reinterpret_cast<UInt32>(stub), kDisplacedLength) == 0) {
		log("StaleActionSequence: refused - the patch's code did not fit; the game's own code runs");
		return false;
	}
	g_original = reinterpret_cast<SetAnimDataFn>(trampoline);
	if (!SafeWrite(kSetAnimData, patch, sizeof(patch))) {
		g_original = nullptr;
		log("StaleActionSequence: refused - could not write the patch; the game's own code runs");
		return false;
	}
	log("StaleActionSequence: installed (%s) at %08X - %s; the actor is named for the calls from 004D83F8 (%s) and "
	    "004E123D (%s); at most %u line(s) a minute%s",
	    g_mode == Mode::Fix ? "fixed" : "probe", kSetAnimData,
	    g_mode == Mode::Fix ? "an actor's action whose animations are freed is reset to none, and each case logged"
	                        : "each case is logged and nothing changed",
	    CallerState(kCallers[0]), CallerState(kCallers[1]), linesPerMinute,
	    g_trace ? "; the trace on: every change of a high process's animations logged" : "");
	return true;
}

}  // namespace ecf::stale_action
