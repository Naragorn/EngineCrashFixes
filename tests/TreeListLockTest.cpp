// The constants and the log line of TreeListLock (src/fixes/TreeListLockLogic.h): the displaced
// entries are long enough for a jump, the key's values map to the modes, and a case's line says
// who met whom and what was done.

#include <cstdio>
#include <cstring>

#include "fixes/TreeListLockLogic.h"

namespace {

using namespace ecf::tree_list;

int g_failures = 0;

void Check(bool condition, const char* what) {
	std::printf("  %s  %s\n", condition ? "ok  " : "FAIL", what);
	if (!condition) {
		++g_failures;
	}
}

bool Has(const char* line, const char* part) {
	return std::strstr(line, part) != nullptr;
}

}  // namespace

int main() {
	std::printf("TreeListLockTest\n");
	Check(ModeOf(0) == Mode::Off && ModeOf(1) == Mode::Fix && ModeOf(2) == Mode::Probe && ModeOf(7) == Mode::Off,
	      "the key: 0 off, 1 fixed, 2 probe, anything else off");
	Check(kWalkDisplaced >= 5 && kDestructorDisplaced >= 5, "both displaced entries hold a five-byte jump");
	Check(sizeof(kAddSiteBytes) == 5 && kAddSiteBytes[0] == 0xE8, "the add site is one call");
	// The call's own displacement names the game's push_back.
	const uint32_t rel = kAddSiteBytes[1] | (kAddSiteBytes[2] << 8) | (kAddSiteBytes[3] << 16) |
	                     (static_cast<uint32_t>(kAddSiteBytes[4]) << 24);
	Check(kAddSite + 5 + rel == kPushBack, "the add site's call goes to the push_back the handler calls");

	Case c;
	c.number = 3;
	c.thread = 416;
	c.otherThread = 552;
	c.what = What::Walk;
	c.otherWhat = What::Add;
	c.mainThread = true;
	char line[384];
	Check(FormatCase(line, sizeof(line), c) > 0, "a case's line fits");
	Check(Has(line, "case 3") && Has(line, "thread 416 (the main thread)") && Has(line, "walk the tree list") &&
	          Has(line, "thread 552") && Has(line, "add a tree to the list") && Has(line, "waited its turn"),
	      "fixed: who came, what for, who was there, and that it waited");
	c.mode = Mode::Probe;
	c.mainThread = false;
	c.what = What::Destroy;
	Check(FormatCase(line, sizeof(line), c) > 0 && Has(line, "not the main thread") && Has(line, "destroy a tree") &&
	          Has(line, "left as it is (probe)"),
	      "probe: the line says nothing was changed");
	char tiny[16];
	Check(FormatCase(tiny, sizeof(tiny), c) == 0, "a line that does not fit is not written");

	std::printf(g_failures == 0 ? "all passed\n" : "%d FAILED\n", g_failures);
	return g_failures == 0 ? 0 : 1;
}
