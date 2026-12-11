// The look through the process manager's four lists for a destroyed actor
// (src/fixes/FreedListedActorLogic.h), over a fake memory: found in the right lists, a list that
// does not end is given up, and the log line names the lists and what was done.

#include <cstdio>
#include <cstring>
#include <map>

#include "fixes/FreedListedActorLogic.h"

namespace {

using namespace ecf::freed_actor;

int g_failures = 0;

void Check(bool condition, const char* what) {
	std::printf("  %s  %s\n", condition ? "ok  " : "FAIL", what);
	if (!condition) {
		++g_failures;
	}
}

struct Memory {
	std::map<uint32_t, uint32_t> words;
	mutable uint32_t reads = 0;
	uint32_t operator()(uint32_t address) const {
		++reads;
		const auto it = words.find(address);
		return it == words.end() ? 0 : it->second;
	}
	// A list of items from the manager's list at offset; further nodes at nodeBase, 8 bytes apart.
	void List(uint32_t offset, uint32_t nodeBase, std::initializer_list<uint32_t> items) {
		uint32_t node = kProcessManager + offset;
		uint32_t n = 0;
		for (uint32_t item : items) {
			words[node] = item;
			const uint32_t next = ++n < items.size() ? nodeBase + 8 * n : 0;
			words[node + kNodeNextOffset] = next;
			node = next;
		}
	}
};

void TestFinds() {
	std::printf("the lists that hold the object\n");
	Memory m;
	m.List(0x68, 0x1000, {0xA0, 0xA1});
	m.List(0x00, 0x2000, {0xB0, 0xDEAD, 0xB2});
	m.List(0x0C, 0x3000, {});
	m.List(0x18, 0x4000, {0xC0, 0xC1, 0xDEAD});
	Check(ListsHolding(0xDEAD, m) == ((1u << 1) | (1u << 3)), "middle high and low, as bits 1 and 3");
	Check(ListsHolding(0xA0, m) == 1u, "the head of the high list is bit 0");
	Check(ListsHolding(0x77, m) == 0, "an object in no list gives 0");
	Check(ListsHolding(0, m) != 0, "an empty head holds 0 - the caller never asks for the null object");
}

void TestEndless() {
	std::printf("a list that does not end\n");
	Memory m;
	m.words[kProcessManager + 0x00] = 0xB0;
	m.words[kProcessManager + 0x04] = kProcessManager + 0x00;  // points at itself
	Check(ListsHolding(0xDEAD, m) == 0, "given up without the object");
	Check(m.reads <= 2 * kMostNodes + 16, "after at most kMostNodes nodes");
}

void TestLine() {
	std::printf("the log line\n");
	Case c;
	c.number = 3;
	c.mode = Mode::Fix;
	c.object = 0x282B6000;
	c.refId = 0xFF001234;
	c.baseId = 0x5A00ABCD;
	c.flags = kFlagTemporary;
	c.hadProcess = true;
	c.lists = (1u << 1) | (1u << 3);
	char line[512];
	FormatCase(line, sizeof(line), c);
	Check(std::strstr(line, "case 3") && std::strstr(line, "FF001234") && std::strstr(line, "5A00ABCD"), "names the actor");
	Check(std::strstr(line, "middle high, low process list") != nullptr, "names the lists");
	Check(std::strstr(line, "temporary, with a process") != nullptr, "says temporary and the process");
	Check(std::strstr(line, "taken out of the list") != nullptr, "the fix says it took it out");
	c.mode = Mode::Probe;
	FormatCase(line, sizeof(line), c);
	Check(std::strstr(line, "the probe changes nothing") != nullptr, "the probe says it changed nothing");
	c.mode = Mode::Fix;
	c.otherThread = true;
	FormatCase(line, sizeof(line), c);
	Check(std::strstr(line, "another thread") != nullptr, "another thread is said and nothing taken out");
	Check(ModeOf(1) == Mode::Fix && ModeOf(2) == Mode::Probe && ModeOf(0) == Mode::Off && ModeOf(7) == Mode::Off, "the modes");
}

}  // namespace

int main() {
	TestFinds();
	TestEndless();
	TestLine();
	std::printf(g_failures == 0 ? "all passed\n" : "%d FAILED\n", g_failures);
	return g_failures == 0 ? 0 : 1;
}
