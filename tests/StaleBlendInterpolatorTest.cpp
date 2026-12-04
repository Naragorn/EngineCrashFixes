// Every flow of the StaleBlendInterpolator probe's decisions (src/fixes/StaleBlendInterpolatorLogic.h):
// the vtable test, the scan over a sequence's items (stale, empty, capped, faulting), the modes, the
// parent walk, the verdict and its precedence, the repeat filter, the class name, and the log lines.

#include <cstdio>
#include <cstring>
#include <map>

#include "fixes/StaleBlendInterpolatorLogic.h"

namespace {

using namespace ecf::stale_blend;

int g_failures = 0;

void Check(bool condition, const char* what) {
	std::printf("  %s  %s\n", condition ? "ok  " : "FAIL", what);
	if (!condition) {
		++g_failures;
	}
}

// A sparse fake memory: dwords by address, 0 where nothing was put.
struct Memory {
	std::map<uint32_t, uint32_t> words;
	uint32_t operator()(uint32_t address) const {
		auto it = words.find(address);
		return it != words.end() ? it->second : 0;
	}
	void Put(uint32_t address, uint32_t value) { words[address] = value; }
};

constexpr uint32_t kArray = 0x87519000;
constexpr uint32_t kBlendFloatVtable = 0x00A7A49C;

// An item array of `count` items, item i's blend interpolator at 0x20000000 + 0x40 * i with a
// NiBlendFloatInterpolator's vtable.
Memory Items(uint32_t count) {
	Memory m;
	for (uint32_t i = 0; i < count; ++i) {
		const uint32_t blend = 0x20000000 + 0x40 * i;
		m.Put(kArray + i * kItemStride + kItemBlendOffset, blend);
		m.Put(blend, kBlendFloatVtable);
	}
	return m;
}

void TestVtables() {
	std::printf("Vtables\n");
	const uint32_t all[] = {0x00A79E54, 0x00A79584, 0x00A7C5B4, 0x00A7C504, 0x00A7A49C, 0x00A7C454, 0x00A7C3A4};
	bool every = true;
	for (uint32_t v : all) {
		every = every && IsBlendVtable(v);
	}
	Check(every, "the seven NiBlend*Interpolator vtables are known");
	Check(!IsBlendVtable(0), "0 is no vtable");
	Check(!IsBlendVtable(0x00A79E50) && !IsBlendVtable(0x00A79E58), "a neighbour of a vtable is not one");
	Check(!IsBlendVtable(0x646E6168), "the crash's text \"hand\" is not one");
	Check(VtableSlotsDistinct(), "the seven take seven slots of the table");
	bool emptyNeverMatches = true;
	for (uint32_t slot = 0; slot < kVtableSlots; ++slot) {
		const uint32_t held = kVtableTable.slots[slot];
		const bool known = IsBlendVtable(held) && VtableSlot(held) == slot;
		bool isOneOfSeven = false;
		for (uint32_t v : all) {
			isOneOfSeven = isOneOfSeven || v == held;
		}
		emptyNeverMatches = emptyNeverMatches && known == isOneOfSeven;
		// Every value that falls into this slot and is not one of the seven: its own empty-slot filler too.
		emptyNeverMatches = emptyNeverMatches && (isOneOfSeven || !IsBlendVtable(slot << kVtableShift));
	}
	Check(emptyNeverMatches, "an empty slot's filler matches nothing that looks there");
	bool anyStray = false;
	for (uint32_t v = 0x00A79000; v < 0x00A7D000; v += 4) {
		bool isOneOfSeven = false;
		for (uint32_t k : all) {
			isOneOfSeven = isOneOfSeven || v == k;
		}
		anyStray = anyStray || (IsBlendVtable(v) != isOneOfSeven);
	}
	Check(!anyStray, "every 4-aligned address around the seven: only the seven match");
}

void TestScan() {
	std::printf("Scan\n");
	Memory m = Items(6);
	Check(NextStale(kArray, 0, 0, m) == kNone, "no items: nothing found");
	Check(NextStale(kArray, 6, 0, m) == kNone, "six live blend interpolators: nothing found");

	m.Put(kArray + 2 * kItemStride + kItemBlendOffset, 0);
	Check(NextStale(kArray, 6, 0, m) == kNone, "an item without a blend interpolator is passed by");

	m = Items(6);
	m.Put(0x20000000 + 0x40 * 4, 0x646E6168);  // item 4's block reused by a string, as in the crash
	Check(NextStale(kArray, 6, 0, m) == 4, "item 4's block holds text: item 4 found");
	Check(NextStale(kArray, 6, 5, m) == kNone, "from item 5 on: nothing more");
	m.Put(0x20000000 + 0x40 * 1, 0);  // a block cleared to zero
	Check(NextStale(kArray, 6, 0, m) == 1, "a vtable of 0 is stale too: item 1 found first");
	Check(NextStale(kArray, 6, 2, m) == 4, "the scan goes on after a find");

	m = Items(kScanCap + 1);
	m.Put(0x20000000 + 0x40 * kScanCap, 0x12345678);
	Check(NextStale(kArray, kScanCap + 1, 0, m) == kNone, "an item past the cap is not scanned");
	m.Put(0x20000000 + 0x40 * (kScanCap - 1), 0x12345678);
	Check(NextStale(kArray, kScanCap + 1, 0, m) == kScanCap - 1, "the last item under the cap is scanned");
	Check(NextStale(kArray, 6, 7, Items(6)) == kNone, "a start past the end finds nothing");
}

// Fake memory where some addresses cannot be read.
struct Guarded {
	Memory memory;
	std::map<uint32_t, bool> unreadable;
	bool operator()(uint32_t address, uint32_t* out) const {
		if (unreadable.count(address) != 0) {
			return false;
		}
		*out = memory(address);
		return true;
	}
};

void TestFault() {
	std::printf("After a fault\n");
	Guarded g;
	g.memory = Items(6);
	Check(FaultingItem(kArray, 6, 0, g) == kNone, "everything reads now: no item named");
	g.unreadable[0x20000000 + 0x40 * 3] = true;  // item 3's block on a page given back
	Check(FaultingItem(kArray, 6, 0, g) == 3, "item 3's block cannot be read: item 3");
	g.unreadable[kArray + 1 * kItemStride + kItemBlendOffset] = true;  // item 1's own slot
	Check(FaultingItem(kArray, 6, 0, g) == 1, "item 1's pointer cannot be read: item 1 first");
	Check(FaultingItem(kArray, 6, 2, g) == 3, "from item 2 on: item 3");
	g.memory.Put(kArray + 4 * kItemStride + kItemBlendOffset, 0);
	g.unreadable.clear();
	g.unreadable[0] = true;
	Check(FaultingItem(kArray, 6, 0, g) == kNone, "an item without a blend interpolator is not read through");
	Check(FaultingItem(kArray, kScanCap + 5, kScanCap, g) == kNone, "nothing past the cap");
}

void TestModes() {
	std::printf("Modes\n");
	Check(ModeOf(0) == Mode::Off, "0: off");
	Check(ModeOf(2) == Mode::Probe, "2: the probe");
	Check(ModeOf(1) == Mode::Probe && FixAsked(1), "1: no fix exists yet - the probe runs, and the log says so");
	Check(!FixAsked(2) && !FixAsked(0), "2 and 0 ask for no fix");
	Check(ModeOf(3) == Mode::Off && ModeOf(-1) == Mode::Off, "values it does not know: off");
}

// A parent chain in fake memory: node -> parent at +0x1C.
struct Tree {
	std::map<uint32_t, uint32_t> parent;
	std::map<uint32_t, bool> unreadable;
	bool operator()(uint32_t address, uint32_t* out) const {
		const uint32_t node = address - kParentOffset;
		if (unreadable.count(node) != 0) {
			return false;
		}
		auto it = parent.find(node);
		*out = it != parent.end() ? it->second : 0;
		return true;
	}
};

void TestReach() {
	std::printf("Parent walk\n");
	Tree t;
	t.parent[0x300] = 0x200;
	t.parent[0x200] = 0x100;  // 0x100 the manager's target, the model's root
	t.parent[0x100] = 0x050;  // the root hangs under magicNode
	Check(Reaches(0x100, 0x100, t) == Reach::Yes, "the root itself");
	Check(Reaches(0x300, 0x100, t) == Reach::Yes, "two levels down: under the root");
	Check(Reaches(0x400, 0x100, t) == Reach::No, "a node with no parent: not under the root");
	Check(Reaches(0x050, 0x100, t) == Reach::No, "the root's own parent: not under it");
	Check(Reaches(0x300, 0, t) == Reach::Unknown, "no root to look for");
	Check(Reaches(0, 0x100, t) == Reach::Unknown, "no node");
	t.unreadable[0x200] = true;
	Check(Reaches(0x300, 0x100, t) == Reach::Unknown, "a parent that cannot be read: not known");
	Tree loop;
	loop.parent[0x10] = 0x20;
	loop.parent[0x20] = 0x10;
	Check(Reaches(0x10, 0x100, loop) == Reach::Unknown, "a loop: given up after the depth cap");
	Check(HasParentChain("NiNode") && HasParentChain("NiTriStrips"), "a node or a shape has a parent");
	Check(!HasParentChain("NiMaterialProperty") && !HasParentChain("NiTexturingProperty"), "a property has none");
	Check(!HasParentChain(nullptr) && !HasParentChain(""), "no class name: not walked");
}

void TestVerdict() {
	std::printf("Verdict\n");
	Facts f;
	f.controllerRead = true;
	f.blend = 0x20093750;
	f.controllerInterp = 0x20093750;
	f.targetUnderOwner = Reach::Yes;
	Check(Judge(f) == Verdict::ControllerHoldsIt, "the controller holds the same dead interpolator");
	f.controllerInterp = 0x1F001230;
	Check(Judge(f) == Verdict::Swapped, "the controller holds another one now: swapped out");
	f.targetUnderOwner = Reach::No;
	Check(Judge(f) == Verdict::OtherModel, "the controller drives a node outside the manager's model");
	f.targetUnderOwner = Reach::Unknown;
	Check(Judge(f) == Verdict::Swapped, "place not known: judged by the interpolator alone");
	f.controllerRead = false;
	f.targetUnderOwner = Reach::No;
	Check(Judge(f) == Verdict::NoController, "no readable controller beats everything");
	Check(std::strlen(VerdictWords(Verdict::NoController)) > 0 && std::strlen(VerdictWords(Verdict::OtherModel)) > 0 &&
	          std::strlen(VerdictWords(Verdict::Swapped)) > 0 && std::strlen(VerdictWords(Verdict::ControllerHoldsIt)) > 0,
	      "every verdict has words");
}

void TestSeen() {
	std::printf("Repeats\n");
	Seen s;
	Check(s.First(0x8C01D19C, 4), "a case the first time: logged");
	Check(!s.First(0x8C01D19C, 4), "the same item of the same sequence again: not logged");
	Check(s.First(0x8C01D19C, 5), "another item of it: logged");
	Check(s.First(0x8C01D200, 4), "the same item of another sequence: logged");
	for (uint32_t i = 0; i < kSeenSlots; ++i) {
		s.First(0x90000000 + i, 0);
	}
	Check(s.First(0x8C01D19C, 4), "pushed out by eight newer cases: logged again");
}

void TestClassNames() {
	std::printf("Class names\n");
	char out[64];
	Check(std::strcmp(ClassFromTypeName(".?AVNiBlendFloatInterpolator@@", out, sizeof(out)), "NiBlendFloatInterpolator") == 0,
	      "an MSVC type name: the class");
	Check(std::strcmp(ClassFromTypeName(".?AUSomeStruct@?A0x1@@", out, sizeof(out)), "SomeStruct") == 0,
	      "a struct's type name: the struct, cut at the first @");
	Check(IsTypeName(".?AVNiNode@@") && IsTypeName(".?AUX@@") && !IsTypeName(".?AW4Enum@@") && !IsTypeName(nullptr),
	      "a class's or a struct's type name, nothing else");
	Check(std::strcmp(ClassFromTypeName(nullptr, out, sizeof(out)), "no class name") == 0, "none: said so");
	Check(std::strcmp(ClassFromTypeName("", out, sizeof(out)), "no class name") == 0, "empty: said so");
	Check(std::strcmp(ClassFromTypeName("Characters\\_Male\\x.kf", out, sizeof(out)), "no class name") == 0,
	      "text that is no type name: no class");
	char small[8];
	Check(std::strcmp(ClassFromTypeName(".?AVNiBlendFloatInterpolator@@", small, sizeof(small)), "NiBlend") == 0,
	      "a short buffer: cut, ended");
}

Case CrashCase() {
	Case c;
	c.sequence = 0x8C01D19C;
	std::strcpy(c.sequenceName, "SpecialIdle_Cast");
	c.state = 1;
	c.owner = 0x88675EF4;
	std::strcpy(c.ownerTargetName, "BASE MagicEffects\\Fireball.NIF");
	c.index = 4;
	c.count = 9;
	c.blendIndex = 0;
	c.interpolator = 0x1E001000;
	c.blend = 0x20093750;
	c.blendRead = true;
	c.blendVtable = 0x72616843;
	std::strcpy(c.blendClass, "no class name");
	c.controller = 0x8A000010;
	c.controllerRead = true;
	std::strcpy(c.controllerClass, "NiAlphaController");
	c.target = 0x8A000100;
	std::strcpy(c.targetName, "Flame");
	c.targetUnderOwner = Reach::Yes;
	c.controllerInterp = 0x20001000;
	std::strcpy(c.controllerInterpClass, "NiBlendFloatInterpolator");
	c.verdict = Verdict::Swapped;
	c.number = 1;
	return c;
}

void TestLines() {
	std::printf("Log lines\n");
	char line[1024];
	Case c = CrashCase();
	const int n = FormatCase(line, sizeof(line), c);
	std::printf("    %s\n", line);
	Check(n > 0 && static_cast<size_t>(n) < sizeof(line), "the line fits");
	Check(std::strstr(line, "Stale blend interpolator (probe): sequence 8C01D19C \"SpecialIdle_Cast\"") == line,
	      "it starts with the probe and the sequence");
	Check(std::strstr(line, "item 4 of 9") != nullptr && std::strstr(line, "blend index 0") != nullptr, "the item");
	Check(std::strstr(line, "20093750 reads vtable 72616843 (no class name)") != nullptr, "the dead pointer and what it reads");
	Check(std::strstr(line, "NiAlphaController") != nullptr && std::strstr(line, "under the manager's model") != nullptr,
	      "the controller and its place");
	Check(std::strstr(line, VerdictWords(Verdict::Swapped)) != nullptr, "the verdict");
	Check(std::strstr(line, "the game's code runs on (case 1)") != nullptr, "nothing changed, the case's number");

	c.blendRead = false;
	FormatCase(line, sizeof(line), c);
	Check(std::strstr(line, "20093750 cannot be read") != nullptr, "an unreadable block: said so");
	c = CrashCase();
	c.controllerRead = false;
	c.verdict = Verdict::NoController;
	FormatCase(line, sizeof(line), c);
	Check(std::strstr(line, "controller 8A000010 cannot be read") != nullptr, "an unreadable controller: said so");
	c = CrashCase();
	c.targetUnderOwner = Reach::No;
	FormatCase(line, sizeof(line), c);
	Check(std::strstr(line, "outside the manager's model") != nullptr, "a controller outside the model");
	c.targetUnderOwner = Reach::Unknown;
	FormatCase(line, sizeof(line), c);
	Check(std::strstr(line, "its place not known") != nullptr, "a place not known");

	char tiny[40];
	const int t = FormatCase(tiny, sizeof(tiny), CrashCase());
	Check(t > 0 && std::strlen(tiny) == sizeof(tiny) - 1, "a short buffer: cut, ended, no overflow");

	const int u = FormatUnreadableSequence(line, sizeof(line), 0x8C01D19C, 3);
	std::printf("    %s\n", line);
	Check(u > 0 && std::strstr(line, "sequence 8C01D19C cannot be read") != nullptr && std::strstr(line, "(case 3)") != nullptr,
	      "a sequence whose count or array cannot be read");
}

}  // namespace

int main() {
	TestVtables();
	TestScan();
	TestFault();
	TestModes();
	TestReach();
	TestVerdict();
	TestSeen();
	TestClassNames();
	TestLines();
	std::printf(g_failures == 0 ? "StaleBlendInterpolatorTest: all passed\n" : "StaleBlendInterpolatorTest: %d failed\n", g_failures);
	return g_failures == 0 ? 0 : 1;
}
