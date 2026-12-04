#include "fixes/StaleBlendInterpolator.h"

#include <windows.h>

#include "EntryDetour.h"
#include "LogBudgetLogic.h"
#include "Memory.h"
#include "Types.h"
#include "fixes/GuardedRead.h"
#include "fixes/StaleBlendDescribe.h"
#include "fixes/StaleBlendInterpolatorLogic.h"

namespace ecf::stale_blend {
namespace {

// SetInterpsWeightAndTime: thiscall(sequence, weight, ease spinner, time), ret 0xC. __fastcall with a
// dummy edx mirrors it: the sequence in ecx, the three floats on the stack, the callee pops them.
using SetInterpsFn = void(__fastcall*)(UInt32 sequence, UInt32 edx, float weight, float ease, float time);

LogFn g_log = nullptr;
SetInterpsFn g_original = nullptr;
SRWLOCK g_lock = SRWLOCK_INIT;  // the budget and the repeat filter
LogBudget g_budget;
Seen g_seen;
volatile LONG g_cases = 0;

// Whether this case gets a line: once per stale item while it is among the recent ones, within the
// budget; says first how many lines the minute before left out.
bool TakeLine(UInt32 sequence, UInt32 index) {
	uint32_t held = 0;
	AcquireSRWLockExclusive(&g_lock);
	const bool first = g_seen.First(sequence, index);
	const bool write = first && g_budget.Take(GetTickCount64(), &held);
	ReleaseSRWLockExclusive(&g_lock);
	if (held != 0) {
		g_log("Stale blend interpolator: %u more line(s) in the minute before, not written (at most %u a minute)", held,
		      g_budget.PerMinute());
	}
	return write;
}

void Report(UInt32 sequence, const ScanResult& scan) {
	if (!TakeLine(sequence, scan.headerFault ? kNone : scan.index)) {
		return;
	}
	const uint32_t number = static_cast<uint32_t>(InterlockedIncrement(&g_cases));
	char line[1024];
	if (scan.headerFault) {
		if (FormatUnreadableSequence(line, sizeof(line), sequence, number) > 0) {
			g_log("%s", line);
		}
		return;
	}
	Case c;
	Describe(sequence, scan, c);
	c.number = number;
	if (FormatCase(line, sizeof(line), c) > 0) {
		g_log("%s", line);
	}
}

// In place of SetInterpsWeightAndTime: the scan, a line for each stale item, then the original as before.
void __fastcall OnSetInterps(UInt32 sequence, UInt32, float weight, float ease, float time) {
	UInt32 from = 0;
	for (;;) {
		const ScanResult scan = ScanGuarded(sequence, from);
		if (scan.headerFault) {
			Report(sequence, scan);
			break;
		}
		if (scan.index == kNone) {
			break;
		}
		Report(sequence, scan);
		from = scan.index + 1;
	}
	g_original(sequence, 0, weight, ease, time);
}

}  // namespace

bool Install(int mode, uint32_t linesPerMinute, LogFn log) {
	static bool s_done = false;
	if (s_done) {
		return g_original != nullptr;
	}
	s_done = true;
	g_log = log;
	g_budget.SetPerMinute(linesPerMinute);
	if (ModeOf(mode) == Mode::Off) {
		log("StaleBlendInterpolator: off - the game's own code runs");
		return false;
	}
	if (!Verify(kSetInterps, kSetInterpsBytes, sizeof(kSetInterpsBytes))) {
		char bytes[32];
		DescribeBytes(kSetInterps, bytes, sizeof(bytes));
		log("StaleBlendInterpolator: refused - SetInterpsWeightAndTime's entry at %08X reads %s, not the game's own "
		    "bytes (another plugin's patch, or another game version); the game's own code runs",
		    kSetInterps, bytes);
		return false;
	}
	constexpr UInt32 kTrampolineCapacity = 16;
	auto* trampoline = static_cast<UInt8*>(AllocExecutable(kTrampolineCapacity));
	if (trampoline == nullptr) {
		log("StaleBlendInterpolator: refused - no executable memory; the game's own code runs");
		return false;
	}
	UInt8 patch[kDisplacedLength];
	if (BuildEntryTrampoline(trampoline, kTrampolineCapacity, reinterpret_cast<UInt32>(trampoline), kSetInterps,
	                         kSetInterpsBytes, kDisplacedLength) == 0 ||
	    BuildEntryPatch(patch, sizeof(patch), kSetInterps, reinterpret_cast<UInt32>(&OnSetInterps), kDisplacedLength) ==
	        0) {
		log("StaleBlendInterpolator: refused - the patch's code did not fit; the game's own code runs");
		return false;
	}
	g_original = reinterpret_cast<SetInterpsFn>(trampoline);
	if (!SafeWrite(kSetInterps, patch, sizeof(patch))) {
		g_original = nullptr;
		log("StaleBlendInterpolator: refused - could not write the patch; the game's own code runs");
		return false;
	}
	log("StaleBlendInterpolator: installed (probe%s) at %08X - each interp array item whose blend interpolator no longer "
	    "is one is logged with its controller's story, and nothing changed; at most %u line(s) a minute",
	    FixAsked(mode) ? "; 1 asks for a fix that does not exist yet, the probe runs" : "", kSetInterps, linesPerMinute);
	return true;
}

}  // namespace ecf::stale_blend
