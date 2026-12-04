// The guarded reads and the probe's scan against real memory, faults included (Windows only: pages are
// reserved without being committed, so a read there raises the access violation a freed pool page
// raises in the game). GuardedRead.cpp's every flow: a clean scan, a stale item, an item whose block
// faults, an item array that faults, a sequence that faults, and the reads of text and type names.

#include <windows.h>

#include <cstdio>
#include <cstring>

#include "fixes/GuardedRead.h"
#include "fixes/StaleBlendInterpolatorLogic.h"

namespace {

using namespace ecf;
using namespace ecf::stale_blend;

int g_failures = 0;

void Check(bool condition, const char* what) {
	std::printf("  %s  %s\n", condition ? "ok  " : "FAIL", what);
	if (!condition) {
		++g_failures;
	}
}

// A page that is reserved and never committed: every read of it faults.
UInt32 Hole() {
	static void* hole = VirtualAlloc(nullptr, 0x1000, MEM_RESERVE, PAGE_NOACCESS);
	return reinterpret_cast<UInt32>(hole);
}

struct Fake {
	UInt32 sequence[0x70 / 4] = {};
	UInt32 items[8 * kItemStride / 4] = {};
	UInt32 blocks[8][0x34 / 4] = {};
	Fake() {
		for (UInt32 i = 0; i < 8; ++i) {
			blocks[i][0] = kBlendVtables[i % 7];
			items[(i * kItemStride + kItemBlendOffset) / 4] = reinterpret_cast<UInt32>(blocks[i]);
		}
		sequence[kSequenceCountOffset / 4] = 8;
		sequence[kSequenceArrayOffset / 4] = reinterpret_cast<UInt32>(items);
	}
	UInt32 Address() const { return reinterpret_cast<UInt32>(sequence); }
	void SetBlend(UInt32 i, UInt32 blend) { items[(i * kItemStride + kItemBlendOffset) / 4] = blend; }
};

class Polymorphic {
public:
	virtual ~Polymorphic() = default;
	virtual int Value() const { return 1; }
};

void TestScan() {
	std::printf("ScanGuarded\n");
	Fake f;
	ScanResult r = ScanGuarded(f.Address(), 0);
	Check(r.index == kNone && !r.unreadable && !r.headerFault && r.count == 8, "eight live items: nothing, count read");

	f.blocks[5][0] = 0x646E6168;
	r = ScanGuarded(f.Address(), 0);
	Check(r.index == 5 && !r.unreadable, "item 5's block holds text: item 5, readable");
	r = ScanGuarded(f.Address(), 6);
	Check(r.index == kNone, "from item 6 on: nothing");

	Fake g;
	g.SetBlend(3, Hole() + 0x750);
	r = ScanGuarded(g.Address(), 0);
	Check(r.index == 3 && r.unreadable && !r.headerFault, "item 3's block on a page given back: item 3, unreadable");
	g.SetBlend(1, 0x00000010);
	r = ScanGuarded(g.Address(), 0);
	Check(r.index == 1 && r.unreadable, "item 1 pointing at page zero: item 1 first");
	r = ScanGuarded(g.Address(), 2);
	Check(r.index == 3 && r.unreadable, "the scan goes on past a fault: item 3");

	Fake h;
	h.sequence[kSequenceArrayOffset / 4] = Hole();
	r = ScanGuarded(h.Address(), 0);
	Check(r.index == 0 && r.unreadable && !r.headerFault, "an item array on a page given back: item 0, unreadable");

	r = ScanGuarded(Hole(), 0);
	Check(r.headerFault && r.index == kNone, "a sequence on a page given back: its count cannot be read");

	Fake e;
	e.sequence[kSequenceCountOffset / 4] = 0;
	e.sequence[kSequenceArrayOffset / 4] = 0;
	r = ScanGuarded(e.Address(), 0);
	Check(r.index == kNone && !r.headerFault, "no items and no array: nothing read, nothing found");
}

void TestReads() {
	std::printf("Guarded reads\n");
	UInt32 value = 0x12345678;
	UInt32 out = 0;
	Check(TryRead32(reinterpret_cast<UInt32>(&value), &out) && out == 0x12345678, "a readable dword");
	Check(!TryRead32(Hole(), &out), "a page given back: false");
	Check(!TryRead32(0, &out), "address 0: false");

	char text[16];
	TryCopyString(reinterpret_cast<UInt32>("magicNode"), text, sizeof(text));
	Check(std::strcmp(text, "magicNode") == 0, "a name copied");
	TryCopyString(reinterpret_cast<UInt32>("Characters\\_Male\\onehand.kf"), text, sizeof(text));
	Check(std::strlen(text) == sizeof(text) - 1, "a long text: cut to the buffer, ended");
	TryCopyString(Hole(), text, sizeof(text));
	Check(text[0] == '\0', "text on a page given back: empty");
	TryCopyString(0, text, sizeof(text));
	Check(text[0] == '\0', "no text: empty");
	// Text that runs into a page given back: what was read before the fault, ended.
	auto* page = static_cast<char*>(VirtualAlloc(nullptr, 0x2000, MEM_RESERVE, PAGE_NOACCESS));
	VirtualAlloc(page, 0x1000, MEM_COMMIT, PAGE_READWRITE);
	std::memcpy(page + 0x1000 - 3, "abc", 3);
	TryCopyString(reinterpret_cast<UInt32>(page + 0x1000 - 3), text, sizeof(text));
	Check(std::strcmp(text, "abc") == 0, "text that runs into a page given back: the part before it");

	Polymorphic object;
	UInt32 vtable = 0;
	TryRead32(reinterpret_cast<UInt32>(&object), &vtable);
	char type[64];
	TryTypeName(vtable, type, sizeof(type));
	Check(std::strstr(type, "Polymorphic") != nullptr, "a vtable's type name, through its object locator");
	TryTypeName(Hole() + 0x10, type, sizeof(type));
	Check(type[0] == '\0', "a vtable on a page given back: no name");
	// Plain data as a "vtable" whose locator word is 0x12345678 (unmapped here): no name, and no fault escapes.
	UInt32 fakeVtable[2] = {0x12345678, 0};
	TryTypeName(reinterpret_cast<UInt32>(&fakeVtable[1]), type, sizeof(type));
	Check(type[0] == '\0', "plain data as a vtable: no name, no fault");
	TryTypeName(0, type, sizeof(type));
	Check(type[0] == '\0', "no vtable: no name");
}

}  // namespace

int main() {
	TestScan();
	TestReads();
	std::printf(g_failures == 0 ? "GuardedReadTest: all passed\n" : "GuardedReadTest: %d failed\n", g_failures);
	return g_failures == 0 ? 0 : 1;
}
