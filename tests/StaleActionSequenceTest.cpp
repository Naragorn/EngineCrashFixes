// Every flow of the StaleActionSequence decisions (src/fixes/StaleActionSequenceLogic.h): the
// verdict for each kind of call, what each mode does with it, the ownership test, the known callers,
// and the log line.

#include <cstdio>
#include <cstring>

#include "fixes/StaleActionSequenceLogic.h"

namespace {

using namespace ecf::stale_action;

int g_failures = 0;

void Check(bool condition, const char* what) {
	std::printf("  %s  %s\n", condition ? "ok  " : "FAIL", what);
	if (!condition) {
		++g_failures;
	}
}

// A HighProcess whose data A is being replaced by B while +0x1F8 holds S, none of the flags set.
Facts Changing() {
	Facts f;
	f.highProcess = true;
	f.oldData = 0x8A000100;
	f.newData = 0x8A000200;
	f.sequence = 0x251AD9B4;
	return f;
}

void TestVerdicts() {
	std::printf("Verdicts\n");
	Facts f = Changing();
	f.highProcess = false;
	Check(Judge(f) == Verdict::NotHighProcess, "a MiddleHighProcess: no action fields, nothing judged");

	f = Changing();
	f.newData = f.oldData;
	Check(Judge(f) == Verdict::SameData, "the same data again: the original changes nothing");
	f.oldData = f.newData = 0;
	Check(Judge(f) == Verdict::SameData, "none and none: the original changes nothing");

	f = Changing();
	f.sequence = 0;
	Check(Judge(f) == Verdict::NoSequence, "no sequence: nothing to go stale");

	f = Changing();
	f.sequence = 1;
	Check(Judge(f) == Verdict::LoadIndex, "1: the save loader's index + 5, left to the loader");
	f.sequence = kLoadIndexCeiling - 1;
	Check(Judge(f) == Verdict::LoadIndex, "0xFFFF: still an index");
	f.sequence = kLoadIndexCeiling;
	f.ownedByOld = true;
	Check(Judge(f) == Verdict::FreedWithOld, "0x10000: a pointer");

	f = Changing();
	f.ownedByNew = true;
	f.ownedByOld = true;
	Check(Judge(f) == Verdict::OwnedElsewhere, "the new data's sequence stays, even if the old one has it too");
	f = Changing();
	f.ownedByFirstPerson = true;
	Check(Judge(f) == Verdict::OwnedElsewhere, "the player's first-person sequence stays");

	f = Changing();
	f.ownedByOld = true;
	Check(Judge(f) == Verdict::FreedWithOld, "the old data's sequence: freed by this change");
	f.newData = 0;
	Check(Judge(f) == Verdict::FreedWithOld, "...also when the 3D is unloaded (new data none)");

	f = Changing();
	Check(Judge(f) == Verdict::AlreadyStale, "nobody's sequence: freed before this change");
	f.oldData = 0;
	Check(Judge(f) == Verdict::AlreadyStale, "...also when new animations are attached to none");
}

void TestActs() {
	std::printf("What each mode does\n");
	const Verdict leave[] = {Verdict::NotHighProcess, Verdict::SameData, Verdict::NoSequence, Verdict::LoadIndex,
	                         Verdict::OwnedElsewhere};
	bool allLeft = true;
	for (const Verdict v : leave) {
		allLeft = allLeft && ActFor(Mode::Fix, v) == Act::Leave && ActFor(Mode::Probe, v) == Act::Leave &&
		          ActFor(Mode::Off, v) == Act::Leave;
	}
	Check(allLeft, "nothing stale: left alone in every mode");
	Check(ActFor(Mode::Fix, Verdict::FreedWithOld) == Act::Reset, "fixed: the old data's sequence reset");
	Check(ActFor(Mode::Fix, Verdict::AlreadyStale) == Act::Reset, "fixed: a stale sequence reset");
	Check(ActFor(Mode::Probe, Verdict::FreedWithOld) == Act::Report, "probe: reported, not changed");
	Check(ActFor(Mode::Probe, Verdict::AlreadyStale) == Act::Report, "probe: a stale one reported too");
	Check(ActFor(Mode::Off, Verdict::FreedWithOld) == Act::Leave, "off: left");

	Check(ModeOf(0) == Mode::Off && ModeOf(1) == Mode::Fix && ModeOf(2) == Mode::Probe, "the INI's 0, 1, 2");
	Check(ModeOf(3) == Mode::Off && ModeOf(-1) == Mode::Off, "anything else is off (the loader checks the range)");
}

void TestOwnership() {
	std::printf("Ownership\n");
	const uint32_t slots[kDataSlotCount] = {0, 0x1000, 0, 0x2000, 0};
	const uint32_t list[] = {0x3000, 0, 0x4000};
	Check(Owns(slots, nullptr, 0, 0x2000), "found in a slot");
	Check(Owns(slots, list, 3, 0x4000), "found in the manager's list");
	Check(!Owns(slots, list, 2, 0x4000), "past the list's count: not looked at");
	Check(!Owns(slots, list, 3, 0x5000), "in neither");
	Check(!Owns(slots, nullptr, 3, 0x3000), "no manager: only the slots");
	Check(!Owns(slots, list, 3, 0), "a null sequence is nobody's (empty slots are not a match)");
	uint32_t longList[kManagerScanCap + 1] = {};
	longList[kManagerScanCap] = 0x6000;
	Check(!Owns(slots, longList, kManagerScanCap + 1, 0x6000), "a count past the cap is read only to the cap");
	longList[kManagerScanCap - 1] = 0x7000;
	Check(Owns(slots, longList, kManagerScanCap + 1, 0x7000), "...the last entry below the cap is read");
}

void TestCallers() {
	std::printf("Known callers\n");
	const CallerSite* a = CallerAt(0x004D83FD);
	Check(a != nullptr && a->reg == RefRegister::Esi, "TESObjectREFR::SetAnimData: the reference in esi");
	Check(a != nullptr && a->windowStart + a->windowLength == a->returnAddress, "...its window ends at the call");
	const CallerSite* b = CallerAt(0x004E1242);
	Check(b != nullptr && b->reg == RefRegister::Ebp, "Set3D's unload: the reference in ebp");
	Check(b != nullptr && b->windowStart + b->windowLength == b->returnAddress, "...its window ends at the call");
	Check(CallerAt(0x004D83F8) == nullptr && CallerAt(0) == nullptr, "any other address: unknown");
	// Each window ends with `call 0x0064FFF0`: E8 and rel32 = 0x0064FFF0 - returnAddress.
	bool calls = true;
	for (const CallerSite& site : kCallers) {
		const uint8_t* call = site.window + site.windowLength - 5;
		const uint32_t rel = static_cast<uint32_t>(call[1]) | static_cast<uint32_t>(call[2]) << 8 |
		                     static_cast<uint32_t>(call[3]) << 16 | static_cast<uint32_t>(call[4]) << 24;
		calls = calls && call[0] == 0xE8 && site.returnAddress + rel == kSetAnimData;
	}
	Check(calls, "both windows end in the call of SetAnimData");
	Check(sizeof(kSetAnimDataBytes) == 15 && kDisplacedLength == 5 && kSetAnimDataBytes[0] == 0x53,
	      "the entry: 15 bytes checked, push ebx and mov ebx,[esp+8] moved");
}

void TestWords() {
	std::printf("The log's words\n");
	Check(std::strcmp(ChangeKind(0x100, 0), "its animations dropped") == 0, "data to none: dropped");
	Check(std::strcmp(ChangeKind(0, 0x100), "new animations attached") == 0, "none to data: attached");
	Check(std::strcmp(ChangeKind(0x100, 0x200), "its animations replaced") == 0, "data to data: replaced");
	Check(std::strcmp(GroupName(34), "CastSelf") == 0 && std::strcmp(GroupName(39), "CastTargetAlt") == 0,
	      "the casts are 34 to 39");
	Check(std::strcmp(GroupName(19), "AttackBow") == 0 && std::strcmp(GroupName(20), "AttackLeft") == 0,
	      "the attacks begin at 19");
	Check(std::strcmp(GroupName(0), "Idle") == 0 && std::strcmp(GroupName(42), "JumpLand") == 0,
	      "0 to 42 named");
	Check(GroupName(43) == nullptr && GroupName(-1) == nullptr, "outside: no name");

	Case c;
	c.act = Act::Reset;
	c.verdict = Verdict::FreedWithOld;
	c.refKnown = true;
	c.refId = 0x140045D6;
	c.baseId = 0x140040EE;
	c.caller = 0x004E1242;
	c.oldData = 0x2A3B4C50;
	c.newData = 0;
	c.action = 2;
	c.sequence = 0x251AD9B4;
	c.group = 34;
	c.after = 0;
	c.number = 3;
	char line[512];
	const int n = FormatCase(line, sizeof(line), c);
	std::printf("        %s\n", line);
	Check(n > 0 && static_cast<size_t>(n) < sizeof(line), "the fixed line fits");
	Check(std::strstr(line, "(fixed)") && std::strstr(line, "actor 140045D6 (base 140040EE)") &&
	          std::strstr(line, "2A3B4C50 -> 00000000") && std::strstr(line, "caller 004E1242") &&
	          std::strstr(line, "action 2 with sequence 251AD9B4") && std::strstr(line, "group 34 CastSelf") &&
	          std::strstr(line, "the old animations'") && std::strstr(line, "reset to none") &&
	          std::strstr(line, "reads 00000000") && std::strstr(line, "(case 3)"),
	      "...it names the actor, the data, the caller, the action, the sequence, its group and the result");

	c.act = Act::Report;
	c.after = c.sequence;
	FormatCase(line, sizeof(line), c);
	std::printf("        %s\n", line);
	Check(std::strstr(line, "(probe)") && std::strstr(line, "left as it was") &&
	          std::strstr(line, "reads 251AD9B4, a sequence that no longer exists"),
	      "the probe's line: left, and still pointing at the freed sequence");

	c.verdict = Verdict::AlreadyStale;
	c.refKnown = false;
	c.group = -1;
	c.oldData = 0;
	c.newData = 0x2A3B4D00;
	FormatCase(line, sizeof(line), c);
	std::printf("        %s\n", line);
	Check(std::strstr(line, "an actor (its reference not known)") && std::strstr(line, "already freed before") &&
	          std::strstr(line, "new animations attached") && !std::strstr(line, "group"),
	      "a stale one with no known reference: said so, no group read");
}

void TestTrace() {
	std::printf("The trace's words\n");
	Check(std::strcmp(VerdictWords(Verdict::NoSequence), "no sequence") == 0 &&
	          std::strcmp(VerdictWords(Verdict::LoadIndex), "the save loader's index - left") == 0 &&
	          std::strcmp(VerdictWords(Verdict::OwnedElsewhere), "the new or the first-person animations' - left") == 0 &&
	          std::strcmp(VerdictWords(Verdict::FreedWithOld), "the old animations' - stale after this change") == 0 &&
	          std::strcmp(VerdictWords(Verdict::AlreadyStale), "freed before - stale already") == 0,
	      "each verdict a traced change can have");
	Check(std::strcmp(VerdictWords(Verdict::NotHighProcess), "not a high process") == 0 &&
	      std::strcmp(VerdictWords(Verdict::SameData), "no change") == 0,
	      "and the two that are not traced");

	Case c;
	c.verdict = Verdict::NoSequence;
	c.refKnown = true;
	c.refId = 0xFF000F92;
	c.baseId = 0x00000FCB;
	c.caller = 0x004E1242;
	c.oldData = 0x2A3B4C50;
	c.newData = 0;
	c.action = -1;
	c.sequence = 0;
	char line[512];
	const int n = FormatTrace(line, sizeof(line), c);
	std::printf("        %s\n", line);
	Check(n > 0 && std::strstr(line, "Stale action sequence trace: actor FF000F92 (base 00000FCB), its animations dropped") &&
	          std::strstr(line, "action -1, sequence 00000000 - no sequence"),
	      "a traced change: who, what, the action and the sequence, and the verdict");
	c.verdict = Verdict::FreedWithOld;
	c.action = 12;
	c.sequence = 0x251AD9B4;
	c.group = 34;
	FormatTrace(line, sizeof(line), c);
	std::printf("        %s\n", line);
	Check(std::strstr(line, "action 12, sequence 251AD9B4 (group 34 CastSelf) - the old animations' - stale after this change") != nullptr,
	      "...with the group when it was read");
}

}  // namespace

int main() {
	TestVerdicts();
	TestActs();
	TestOwnership();
	TestCallers();
	TestWords();
	TestTrace();
	if (g_failures != 0) {
		std::printf("%d check(s) failed\n", g_failures);
		return 1;
	}
	std::printf("all checks passed\n");
	return 0;
}
