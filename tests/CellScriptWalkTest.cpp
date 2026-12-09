// The cell's script walk with the check after each script (src/fixes/CellScriptWalkLogic.h), over a
// list that behaves as the game's: the first node a part of the cell, a removal at the head pulling
// the second node forward and freeing it, an insert at the head pushing the head's item into a new
// second node. Scripts take out the next reference, themselves, both, or put one in; the walk must
// visit what is in the list and never read a freed node.

#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <vector>

#include "fixes/CellScriptWalkLogic.h"

namespace {

using namespace ecf::cell_walk;

int g_failures = 0;

void Check(bool condition, const char* what) {
	std::printf("  %s  %s\n", condition ? "ok  " : "FAIL", what);
	if (!condition) {
		++g_failures;
	}
}

struct Node {
	uint32_t item;
	uint32_t next;
};

constexpr uint32_t kPoolSize = 32;

// A cell with its list, the heap the nodes come from, and the port the walk uses.
struct World {
	struct Cell {
		uint8_t before[kCellListOffset];
		Node head;
	} cell = {};
	Node pool[kPoolSize] = {};
	bool used[kPoolSize] = {};
	bool poisonFreed = true;    // the heap writes a link into a freed node's first word
	bool freedUnreadable = false;  // a freed node's page is gone
	uint32_t playerCell = 1;
	std::map<uint32_t, std::function<bool(World&)>> scripts;  // by reference
	std::map<uint32_t, bool> no3D;
	std::vector<uint32_t> ran;
	std::vector<Change> reports;
	uint32_t freedReads = 0;
	int locks = 0;

	static uint32_t At(const void* p) { return static_cast<uint32_t>(reinterpret_cast<uintptr_t>(p)); }
	static Node* NodeAt(uint32_t address) { return reinterpret_cast<Node*>(static_cast<uintptr_t>(address)); }
	uint32_t CellAddress() { return At(&cell); }
	uint32_t Head() { return At(&cell.head); }
	bool Freed(uint32_t address) {
		for (uint32_t i = 0; i < kPoolSize; ++i) {
			if (address == At(&pool[i])) {
				return !used[i];
			}
		}
		return false;
	}
	Node* Alloc() {
		for (uint32_t i = 0; i < kPoolSize; ++i) {
			if (!used[i]) {
				used[i] = true;
				return &pool[i];
			}
		}
		return nullptr;
	}
	void Free(Node* node) {
		used[node - pool] = false;
		if (poisonFreed) {
			node->item = At(&pool[kPoolSize - 1]);
		}
	}
	// The game's list: AddHead, AddTail and Remove.
	void AddHead(uint32_t ref) {
		if (cell.head.item == 0) {
			cell.head.item = ref;
			return;
		}
		Node* node = Alloc();
		*node = cell.head;
		cell.head = {ref, At(node)};
	}
	void AddTail(uint32_t ref) {
		if (cell.head.item == 0) {
			cell.head.item = ref;
			return;
		}
		Node* last = &cell.head;
		while (last->next != 0) {
			last = NodeAt(last->next);
		}
		Node* node = Alloc();
		*node = {ref, 0};
		last->next = At(node);
	}
	void Remove(uint32_t ref) {
		if (cell.head.item == ref) {
			if (cell.head.next != 0) {
				Node* second = NodeAt(cell.head.next);
				cell.head = *second;
				Free(second);
			} else {
				cell.head.item = 0;
			}
			return;
		}
		for (Node* before = &cell.head; before->next != 0; before = NodeAt(before->next)) {
			Node* node = NodeAt(before->next);
			if (node->item == ref) {
				before->next = node->next;
				Free(node);
				return;
			}
		}
	}

	// The port.
	void Lock(uint32_t) { ++locks; }
	void Unlock(uint32_t) { --locks; }
	uint32_t PlayerCell() { return playerCell; }
	uint32_t Item(uint32_t node) {
		freedReads += Freed(node) ? 1u : 0u;
		return NodeAt(node)->item;
	}
	uint32_t Next(uint32_t node) {
		freedReads += Freed(node) ? 1u : 0u;
		return NodeAt(node)->next;
	}
	bool Has3D(uint32_t ref) { return no3D.count(ref) == 0; }
	uint32_t Flags(uint32_t) { return 0; }
	bool IsActor(uint32_t) { return false; }
	bool RunScript(uint32_t ref) {
		ran.push_back(ref);
		const auto script = scripts.find(ref);
		return script != scripts.end() ? script->second(*this) : false;
	}
	bool ReadPair(uint32_t address, uint32_t* first, uint32_t* second) {
		if (freedUnreadable && Freed(address)) {
			return false;
		}
		*first = NodeAt(address)->item;
		*second = NodeAt(address)->next;
		return true;
	}
	void Report(uint32_t, const Visit&, const Recheck& recheck) { reports.push_back(recheck.change); }
	void Harmless() { ++harmless; }
	uint32_t harmless = 0;

	bool Ran(std::vector<uint32_t> expected) const { return ran == expected; }
};

void Fill(World& w, std::vector<uint32_t> refs) {
	for (uint32_t ref : refs) {
		w.AddTail(ref);
	}
}

void TestPlainWalk() {
	std::printf("A list no script changes\n");
	World w;
	Fill(w, {10, 20, 30, 40});
	w.no3D[30] = true;
	const bool quit = Walk(w, w.CellAddress(), false, false, Mode::Fix);
	Check(!quit && w.Ran({10, 20, 40}), "every reference with 3D runs, in the list's order");
	Check(w.reports.empty() && w.locks == 0, "no case, the lock given back");
	World all;
	Fill(all, {10, 20, 30});
	all.no3D[20] = true;
	Walk(all, all.CellAddress(), true, false, Mode::Fix);
	Check(all.Ran({10, 20, 30}), "with the 3D ignored the one without runs too");
	World empty;
	Check(!Walk(empty, empty.CellAddress(), false, false, Mode::Fix) && empty.ran.empty(), "an empty list");
}

void TestQuits() {
	std::printf("The walk's two ends before the list's\n");
	World w;
	Fill(w, {10, 20, 30});
	w.scripts[20] = [](World&) { return true; };
	Check(Walk(w, w.CellAddress(), false, false, Mode::Fix) && w.Ran({10, 20}), "a script's true ends it with true");
	World ignore;
	Fill(ignore, {10, 20, 30});
	ignore.scripts[20] = [](World&) { return true; };
	Check(!Walk(ignore, ignore.CellAddress(), true, false, Mode::Fix) && ignore.Ran({10, 20, 30}),
	      "...not with the 3D ignored");
	World moved;
	Fill(moved, {10, 20, 30});
	moved.scripts[10] = [](World& world) {
		world.playerCell = 2;
		return false;
	};
	Check(Walk(moved, moved.CellAddress(), false, false, Mode::Fix) && moved.Ran({10}) && moved.locks == 0,
	      "the player in another cell ends it with true");
}

void TestNextTakenOut() {
	std::printf("A script takes the next reference out\n");
	World w;
	Fill(w, {10, 20, 30, 40});
	w.scripts[20] = [](World& world) {
		world.Remove(30);
		return false;
	};
	Walk(w, w.CellAddress(), false, false, Mode::Fix);
	Check(w.Ran({10, 20, 40}) && w.freedReads == 0, "the walk goes on behind the gap, no freed node read");
	Check(w.reports.size() == 1 && w.reports[0] == Change::NextChanged, "one case: the node after is another");
	World last;
	Fill(last, {10, 20});
	last.scripts[10] = [](World& world) {
		world.Remove(20);
		return false;
	};
	Walk(last, last.CellAddress(), false, false, Mode::Fix);
	Check(last.Ran({10}) && last.freedReads == 0, "the last one taken out: the walk ends");
	World probe;
	Fill(probe, {10, 20, 30, 40});
	probe.scripts[20] = [](World& world) {
		world.Remove(30);
		return false;
	};
	Walk(probe, probe.CellAddress(), false, false, Mode::Probe);
	Check(probe.reports.size() >= 1 && probe.freedReads > 0, "the probe reports it and walks on as the game: the freed node read");
}

void TestSelfTakenOut() {
	std::printf("A script takes its own reference out\n");
	World head;
	Fill(head, {10, 20, 30});
	head.scripts[10] = [](World& world) {
		world.Remove(10);
		return false;
	};
	Walk(head, head.CellAddress(), false, false, Mode::Fix);
	Check(head.Ran({10, 20, 30}) && head.freedReads == 0, "from the head: the walk goes on at the head, which holds the second");
	Check(head.reports.size() == 1 && head.reports[0] == Change::SelfGoneHead, "one case: gone from the first node");
	World only;
	Fill(only, {10});
	only.scripts[10] = [](World& world) {
		world.Remove(10);
		return false;
	};
	Walk(only, only.CellAddress(), false, false, Mode::Fix);
	Check(only.Ran({10}) && only.reports.size() == 1 && only.reports[0] == Change::SelfGoneHead,
	      "the list's only one: the empty head is looked at once more and the walk ends");
	World middle;
	Fill(middle, {10, 20, 30});
	middle.scripts[20] = [](World& world) {
		world.Remove(20);
		return false;
	};
	Walk(middle, middle.CellAddress(), false, false, Mode::Fix);
	Check(middle.Ran({10, 20}) && middle.freedReads == 0 && middle.reports.size() == 1 &&
	          middle.reports[0] == Change::SelfGone,
	      "from the middle: the walk of this cell ends for the frame");
	World both;
	Fill(both, {10, 20, 30, 40});
	both.scripts[20] = [](World& world) {
		world.Remove(20);
		world.Remove(30);
		return false;
	};
	Walk(both, both.CellAddress(), false, false, Mode::Fix);
	Check(both.Ran({10, 20}) && both.freedReads == 0, "itself and the next, the heap marking freed nodes: ends, nothing freed read");
	World gone;
	gone.freedUnreadable = true;
	gone.poisonFreed = false;
	Fill(gone, {10, 20, 30, 40});
	gone.scripts[20] = [](World& world) {
		world.Remove(20);
		world.Remove(30);
		return false;
	};
	Walk(gone, gone.CellAddress(), false, false, Mode::Fix);
	Check(gone.Ran({10, 20}) && gone.freedReads == 0, "the freed node's page gone: the read fails, the walk ends");
}

void TestPutIn() {
	std::printf("A script puts a reference in\n");
	World w;
	Fill(w, {10, 20, 30});
	w.scripts[10] = [](World& world) {
		world.AddHead(99);
		return false;
	};
	Walk(w, w.CellAddress(), false, false, Mode::Fix);
	Check(w.Ran({10, 20, 30}) && w.reports.empty() && w.harmless == 1,
	      "at the head while the walk stands on it: the same next node - harmless, counted, none run twice");
	World later;
	Fill(later, {10, 20, 30});
	later.scripts[20] = [](World& world) {
		world.AddHead(99);
		return false;
	};
	Walk(later, later.CellAddress(), false, false, Mode::Fix);
	Check(later.Ran({10, 20, 30}) && later.reports.empty(), "at the head while the walk stands further on: no case");
	World swap;
	Fill(swap, {10, 20, 30});
	swap.scripts[10] = [](World& world) {
		world.Remove(10);
		world.AddHead(10);
		return false;
	};
	Walk(swap, swap.CellAddress(), false, false, Mode::Fix);
	Check(swap.Ran({10, 20, 30}) && swap.freedReads == 0, "taken out and put back at the head: each runs once");
}

void TestEndless() {
	std::printf("A list that does not end\n");
	World w;
	Fill(w, {10, 20});
	World::NodeAt(w.cell.head.next)->next = w.Head();  // a ring
	struct Ring {
		World& w;
		bool ReadPair(uint32_t address, uint32_t* first, uint32_t* second) { return w.ReadPair(address, first, second); }
	} ring{w};
	const Recheck recheck = After(ring, w.Head(), Visit{w.Head(), 77, 0});
	Check(recheck.change == Change::Unreadable && recheck.next == 0, "the search gives up and ends the walk");
}

void TestLine() {
	std::printf("The log's line\n");
	Case c;
	c.number = 3;
	c.mode = Mode::Fix;
	c.change = Change::NextChanged;
	c.cellId = 0x6051;
	c.ref = 0x12345678;
	c.refId = 0xFF000800;
	c.node = 0x11112222;
	c.next = 0x33334444;
	c.nextNow = 0x55556666;
	char line[512];
	Check(FormatCase(line, sizeof(line), c) > 0 && std::strstr(line, "case 3") && std::strstr(line, "00006051") &&
	          std::strstr(line, "FF000800") && std::strstr(line, "goes on at 55556666, not at 33334444"),
	      "the fixed case names the cell, the reference and both nodes");
	c.mode = Mode::Probe;
	Check(FormatCase(line, sizeof(line), c) > 0 && std::strstr(line, "the probe"), "the probe's says nothing changed");
	c.mode = Mode::Fix;
	c.nextNow = 0;
	Check(FormatCase(line, sizeof(line), c) > 0 && std::strstr(line, "ends for this frame"), "an ended walk says so");
	Check(ModeOf(0) == Mode::Off && ModeOf(1) == Mode::Fix && ModeOf(2) == Mode::Probe && ModeOf(7) == Mode::Off,
	      "the modes");
}

}  // namespace

int main() {
	TestPlainWalk();
	TestQuits();
	TestNextTakenOut();
	TestSelfTakenOut();
	TestPutIn();
	TestEndless();
	TestLine();
	std::printf("%s (%d failure(s))\n", g_failures == 0 ? "PASS" : "FAIL", g_failures);
	return g_failures == 0 ? 0 : 1;
}
