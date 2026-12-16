// The queue's array (src/fixes/DeletionQueueLogic.h): entries come off the end with the counts kept as the
// game keeps them, holes are skipped, and a frame always takes one.

#include <cstdio>

#include "fixes/DeletionQueueLogic.h"

namespace {

using namespace ecf::deletion_queue;

int g_failures = 0;

void Check(bool condition, const char* what) {
	std::printf("  %s  %s\n", condition ? "ok  " : "FAIL", what);
	g_failures += condition ? 0 : 1;
}

}  // namespace

int main() {
	uint32_t slots[8] = {0x10, 0, 0x30, 0, 0, 0, 0, 0};
	Array queue{0, 0, 8, 4, 2, 8};
	Check(TakeLast(queue, slots) == 0x30, "the last entry comes first, the empty place behind it skipped");
	Check(queue.size == 2 && queue.used == 1 && slots[2] == 0, "its place is empty and both counts follow");
	Check(TakeLast(queue, slots) == 0x10, "then the one before, over a hole");
	Check(queue.size == 0 && queue.used == 0, "the array is empty");
	Check(TakeLast(queue, slots) == 0 && queue.size == 0 && queue.used == 0, "an empty array gives nothing");
	Check(queue.capacity == 8 && queue.growBy == 8, "the capacity is left alone");
	Check(GoesOn(0, 999, 10), "a frame takes one whatever the time");
	Check(GoesOn(1, 9, 10) && !GoesOn(1, 10, 10), "and more only while it has time left");
	Check(ModeOf(1) == Mode::Fix && ModeOf(2) == Mode::Probe && ModeOf(0) == Mode::Off && ModeOf(7) == Mode::Off,
	      "the key's values");
	std::printf("%s\n", g_failures == 0 ? "PASS" : "FAIL");
	return g_failures == 0 ? 0 : 1;
}
