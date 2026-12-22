// The game's walk over an actor list (0x00674200's loop) against removals in the middle of it
// (src/fixes/ProcessListWalkLogic.h): with nodes freed at once it reads freed memory, with nodes kept it does not.

#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <vector>

#include "fixes/ProcessListWalkLogic.h"

namespace {

using namespace ecf::list_walk;

int g_failures = 0;

void Check(bool condition, const char* what) {
	std::printf("  %s  %s\n", condition ? "ok  " : "FAIL", what);
	if (!condition) {
		++g_failures;
	}
}

constexpr uint32_t kHead = 0x1000;

struct Memory {
	std::map<uint32_t, uint32_t> words;
	std::set<uint32_t> freed;
	uint32_t badReads = 0;
	uint32_t Read(uint32_t address) {
		if (freed.count(address & ~7u) != 0) {
			++badReads;
		}
		return words[address];
	}
	void Write(uint32_t address, uint32_t value) { words[address] = value; }
};

struct Game {
	Memory memory;
	Kept<64> kept;
	bool keep = true;
	bool clear = true;  // false: another thread took it out

	explicit Game(uint32_t actors) {
		uint32_t node = kHead;
		for (uint32_t i = 1; i <= actors; ++i) {
			memory.words[node] = i;
			const uint32_t next = i < actors ? 0x2000 + 8 * i : 0;
			memory.words[node + 4] = next;
			node = next;
		}
	}
	void Drop(uint32_t node) {
		if (keep) {
			kept.Put(node, clear, memory);
		} else {
			memory.freed.insert(node);
		}
	}
	// RemoveReference 0x0067B320.
	void Remove(uint32_t actor) {
		if (memory.words[kHead] == actor) {
			const uint32_t second = memory.words[kHead + 4];
			if (second == 0) {
				memory.words[kHead] = 0;
				return;
			}
			memory.words[kHead + 4] = memory.words[second + 4];
			memory.words[kHead] = memory.words[second];
			Drop(second);
			return;
		}
		for (uint32_t node = kHead; node != 0; node = memory.words[node + 4]) {
			const uint32_t next = memory.words[node + 4];
			if (next != 0 && memory.words[next] == actor) {
				Drop(UnlinkAfter(node, actor, memory));
				return;
			}
		}
	}
	std::vector<uint32_t> List() {
		std::vector<uint32_t> out;
		for (uint32_t node = kHead; node != 0 && memory.words[node] != 0; node = memory.words[node + 4]) {
			out.push_back(memory.words[node]);
		}
		return out;
	}
	// The walk; the check of the list's first node as the game has it.
	std::vector<uint32_t> Walk(const std::function<void(uint32_t)>& update) {
		std::vector<uint32_t> seen;
		uint32_t node = kHead;
		bool again = true;
		while (node != 0 && memory.badReads == 0 && seen.size() < 100) {
			const uint32_t item = memory.Read(node);
			const uint32_t next = memory.Read(node + 4);
			if (item == 0 && next == 0) {
				break;
			}
			node = next;
			if (item == 0) {
				continue;
			}
			seen.push_back(item);
			update(item);
			if (again) {
				if (memory.words[kHead] != item || memory.words[kHead + 4] != node) {
					node = kHead;
				} else {
					again = false;
				}
			}
		}
		kept.Release([this](uint32_t n) { memory.freed.insert(n); });
		return seen;
	}
};

void TestNextRemoved() {
	std::printf("the next actor is taken out by the current one's update\n");
	for (const bool keep : {false, true}) {
		Game game(5);
		game.keep = keep;
		const auto seen = game.Walk([&](uint32_t actor) {
			if (actor == 3) {
				game.Remove(4);
			}
		});
		if (!keep) {
			Check(game.memory.badReads != 0, "freed at once, the walk reads the freed node (the game's crash)");
		} else {
			Check(game.memory.badReads == 0, "kept, it does not");
			Check(seen == std::vector<uint32_t>({1, 2, 3, 5}), "and every other actor is still visited");
			Check(game.List() == std::vector<uint32_t>({1, 2, 3, 5}), "the list is as the game leaves it");
			Check(game.memory.freed.size() == 1 && game.kept.Count() == 0, "the node is freed after the walk");
		}
	}
}

void TestSeveral() {
	std::printf("several in a row, the last one, and the first\n");
	Game run(6);
	auto seen = run.Walk([&](uint32_t actor) {
		if (actor == 2) {
			run.Remove(3);
			run.Remove(4);
			run.Remove(5);
		}
	});
	Check(run.memory.badReads == 0 && seen == std::vector<uint32_t>({1, 2, 6}), "a chain of kept nodes leads back to the list");
	Game backwards(6);
	seen = backwards.Walk([&](uint32_t actor) {
		if (actor == 2) {
			backwards.Remove(4);
			backwards.Remove(3);
		}
	});
	Check(backwards.memory.badReads == 0 && seen == std::vector<uint32_t>({1, 2, 5, 6}), "in the other order too");
	Game last(3);
	seen = last.Walk([&](uint32_t actor) {
		if (actor == 2) {
			last.Remove(3);
		}
	});
	Check(last.memory.badReads == 0 && seen == std::vector<uint32_t>({1, 2}), "the last actor taken out ends the walk");
	Game first(4);
	seen = first.Walk([&](uint32_t actor) {
		if (actor == 1 && first.memory.words[kHead] == 1) {
			first.Remove(1);
		}
	});
	Check(first.memory.badReads == 0 && first.List() == std::vector<uint32_t>({2, 3, 4}), "the first actor taken out frees the second node");
}

void TestOtherThread() {
	std::printf("the loading thread takes actors out while the walk stands before them\n");
	Game game(6);
	game.clear = false;
	const auto seen = game.Walk([&](uint32_t actor) {
		if (actor == 2) {
			game.Remove(3);
			game.Remove(4);
		}
	});
	Check(game.memory.badReads == 0, "nothing freed is read");
	Check(seen == std::vector<uint32_t>({1, 2, 3, 4, 5, 6}), "the walk still sees the moved actors, as if it had been faster");
	Check(game.List() == std::vector<uint32_t>({1, 2, 5, 6}) && game.memory.freed.size() == 2, "the list is right and both nodes are freed after");
}

void TestSmall() {
	std::printf("the parts\n");
	Memory memory;
	memory.words = {{0x10, 7}, {0x14, 0x20}, {0x20, 8}, {0x24, 0}};
	Check(UnlinkAfter(0x10, 9, memory) == 0 && memory.words[0x14] == 0x20, "another item is not unlinked");
	Check(UnlinkAfter(0x20, 8, memory) == 0, "nor what is not there");
	Kept<1> kept;
	kept.Put(0x10, true, memory);
	kept.Put(0x20, true, memory);
	Check(kept.Count() == 1 && kept.Lost() == 1 && memory.words[0x20] == 0, "without room a node is lost, not freed");
	memory.words[0x40] = 0x99;
	Check(OnStack(0x99, 0x30, 0x44, memory) && !OnStack(0x99, 0x30, 0x40, memory), "the stack is searched up to its end");
	Check(ModeOf(0) == Mode::Off && ModeOf(1) == Mode::Fix && ModeOf(2) == Mode::Probe, "the INI's values");
	Case c;
	c.number = 1;
	c.mode = Mode::Fix;
	c.walk = "low";
	c.refId = 0xC535F;
	c.callers[0] = 0x67B3CE;
	c.callerCount = 1;
	char line[512];
	FormatCase(line, sizeof(line), c);
	Check(std::strstr(line, "000C535F") && std::strstr(line, "low list") && std::strstr(line, "kept") && std::strstr(line, "0067B3CE"), "the line");
	c.otherThread = true;
	FormatCase(line, sizeof(line), c);
	Check(std::strstr(line, "another thread") && std::strstr(line, "kept"), "another thread's removal is kept too");
	c.mode = Mode::Probe;
	FormatCase(line, sizeof(line), c);
	Check(std::strstr(line, "freed (the game's own code)") != nullptr, "the probe says the node was freed");
	Check(KeepNode(Mode::Fix, {false, false}) && KeepNode(Mode::Fix, {false, true}), "another thread's node is always kept");
	Check(KeepNode(Mode::Fix, {true, true}) && !KeepNode(Mode::Fix, {true, false}), "the main thread's only during a walk");
	Check(ScanEnd(0x124FFD00, 0x400, 0x12500000) == 0x12500000, "the look for callers ends with the thread's stack");
	Check(ScanEnd(0x12400000, 0x400, 0x12500000) == 0x12400400, "and after its reach when the stack goes on");
	Check(!KeepNode(Mode::Probe, {false, true}) && !KeepNode(Mode::Probe, {true, true}), "the probe keeps none");
}

}  // namespace

int main() {
	TestNextRemoved();
	TestSeveral();
	TestOtherThread();
	TestSmall();
	std::printf("%d failure(s)\n", g_failures);
	return g_failures == 0 ? 0 : 1;
}
