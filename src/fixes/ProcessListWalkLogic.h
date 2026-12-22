#pragma once

// [Fixes] ProcessListWalk: a node taken out of an actor list by another thread, or while the game walks the list, stays
// readable until no walk can stand on it.
//
// What the game does (Oblivion 1.2.0.416, read in the shipped bytes): each frame the main thread walks the lists the
// process manager keeps its actors in - ProcessLists::UpdateLowList 0x00673C10, UpdateMiddleLowList 0x00673E90 and
// UpdateMiddleHighList 0x00674200. A walk loads the next node into a register before it updates the actor. Meanwhile a
// cell that loads in the background gets its changes from the save on the loading thread (TESWorldSpace::LoadCell
// 0x004F1630 -> TESSaveLoadGame::InitForms -> Actor::LoadGame 0x006022F0, FinishInitLoadGame 0x00602A70), and those move
// actors from list to list. Nothing makes one thread wait for the other. ReferenceProcessList::RemoveReference
// 0x0067B320 frees the node - or, for the list's first actor, the second node, whose content goes into the first. The
// node the walk holds is then eight free bytes, soon some other list's, and the walk goes on in that list.
//
// Seen: 0x0067425E with the item 0x0000000A and 0x005E1DD9 on a character still being made, both at a cell change of a
// flight round the Imperial City (2026-12-22). Measured by the probe: the loading thread took an actor out during a walk
// 12 times in six flights; none of the six crashed. That this is what happened in the two crashes is derived.
//
// The fix has two parts.
//  - Nodes: one the loading thread takes out, or the main thread during a walk, is unlinked as always but freed only
//    when a walk has returned. The main thread reads no list at that point, so nothing can stand on it. Its next is
//    left alone and leads back to the list. The item stays when another thread took it out: that actor lives, it only
//    changed its list. It is set to null when the main thread took it out, for the actor may be deleted right after; the
//    walks pass over a null item by themselves (0x00673C68, 0x00673F19, 0x00674258).
//  - Changes: AddReference 0x0067B260 and RemoveReference take turns, so that two threads never change a list at once.
//    A thread waits kMostWaitMs at most and then goes on as the game does: a wait without an end could stop the game.
// The probe only logs.
//
// Plain values only (ProcessListWalkTest): addresses are 32-bit numbers, the memory behind a port.

#include <cstdint>
#include <cstdio>

namespace ecf::list_walk {

enum class Mode : uint8_t { Off, Fix, Probe };

constexpr Mode ModeOf(int key) {
	return key == 1 ? Mode::Fix : key == 2 ? Mode::Probe : Mode::Off;
}

constexpr uint32_t kNodeNextOffset = 0x04;

struct WalkSite {
	uint32_t entry;
	uint8_t bytes[5];  // sub esp,n / push ebx / push ebp: whole instructions, nothing relative
	const char* name;
};
// thiscall(float, bool), ret 8.
constexpr WalkSite kWalks[] = {
	{0x00673C10, {0x83, 0xEC, 0x0C, 0x53, 0x55}, "low"},
	{0x00673E90, {0x83, 0xEC, 0x14, 0x53, 0x55}, "middle low"},
	{0x00674200, {0x83, 0xEC, 0x10, 0x53, 0x55}, "middle high"},
};
constexpr uint32_t kWalkCount = 3;

// In RemoveReference: call BSSimpleList::Remove 0x0065C620 on the node before the actor's; call the pool's free
// 0x00401F20 on the second node after its content went into the first.
constexpr uint32_t kUnlinkCall = 0x0067B3C9;
constexpr uint8_t kUnlinkCallBytes[] = {0xE8, 0x52, 0x12, 0xFE, 0xFF};
constexpr uint32_t kFreeCall = 0x0067B3EA;
constexpr uint8_t kFreeCallBytes[] = {0xE8, 0x31, 0x6B, 0xD8, 0xFF};
// The whole of the two functions, for the turns. Whole instructions, nothing relative.
constexpr uint32_t kRemoveEntry = 0x0067B320;  // push ebp / push esi / push edi / mov edi,ecx
constexpr uint8_t kRemoveBytes[] = {0x55, 0x56, 0x57, 0x8B, 0xF9};
constexpr uint32_t kAddEntry = 0x0067B260;  // push esi / push edi / mov edi,[esp+0Ch]
constexpr uint8_t kAddBytes[] = {0x56, 0x57, 0x8B, 0x7C, 0x24, 0x0C};
constexpr uint32_t kMostWaitMs = 20;
constexpr uint32_t kListRemove = 0x0065C620;
constexpr uint32_t kFree = 0x00401F20;

// Who takes a node out, as far as it matters for freeing it.
struct Removal {
	bool mainThread = false;
	bool walking = false;  // the main thread is in a walk; only its own answer is certain
};

// Another thread's node is always kept: whether a walk begins right now is not known there.
constexpr bool KeepNode(Mode mode, const Removal& r) {
	return mode == Mode::Fix && (!r.mainThread || r.walking);
}

// The nodes put aside. One that finds no room is never freed: eight bytes lost, nothing read freed.
template <uint32_t Capacity>
class Kept {
public:
	template <class Memory>
	void Put(uint32_t node, bool clearItem, Memory& memory) {
		if (clearItem) {
			memory.Write(node, 0);
		}
		if (m_count < Capacity) {
			m_nodes[m_count++] = node;
		} else {
			++m_lost;
		}
	}
	template <class Free>
	void Release(Free free) {
		for (uint32_t i = 0; i < m_count; ++i) {
			free(m_nodes[i]);
		}
		m_count = 0;
	}
	uint32_t Count() const { return m_count; }
	uint32_t Lost() const { return m_lost; }

private:
	uint32_t m_nodes[Capacity] = {};
	uint32_t m_count = 0;
	uint32_t m_lost = 0;
};

// Takes the node after `before` out of the list and returns it; 0 when there is none or it does not hold the item.
template <class Memory>
uint32_t UnlinkAfter(uint32_t before, uint32_t item, Memory& memory) {
	const uint32_t node = memory.Read(before + kNodeNextOffset);
	if (node == 0 || memory.Read(node) != item) {
		return 0;
	}
	memory.Write(before + kNodeNextOffset, memory.Read(node + kNodeNextOffset));
	return node;
}

// Whether the value stands on the stack between two addresses: the walk's next node, pushed by what it called.
template <class Memory>
bool OnStack(uint32_t value, uint32_t from, uint32_t to, Memory& memory) {
	for (uint32_t at = from; at < to; at += 4) {
		if (memory.Read(at) == value) {
			return true;
		}
	}
	return false;
}

// Where the look for callers ends: `reach` bytes on, but never past the thread's stack. A read there is caught, yet a
// crash logger writes a report of it all the same (seen in two test flights, 2026-12-22).
constexpr uint32_t ScanEnd(uint32_t from, uint32_t reach, uint32_t stackBase) {
	return stackBase > from && stackBase - from < reach ? stackBase : from + reach;
}

constexpr uint32_t kMostCallers = 14;

struct Case {
	uint32_t number = 0;
	Mode mode = Mode::Off;
	const char* walk = "";
	uint32_t refId = 0;
	uint32_t node = 0;
	bool otherThread = false;
	uint32_t callers[kMostCallers] = {};
	uint32_t callerCount = 0;
};

inline int FormatCase(char* out, uint32_t capacity, const Case& c) {
	char callers[kMostCallers * 9 + 1] = "";
	uint32_t used = 0;
	for (uint32_t i = 0; i < c.callerCount && i < kMostCallers; ++i) {
		used += static_cast<uint32_t>(std::snprintf(callers + used, sizeof(callers) - used, " %08X", c.callers[i]));
	}
	return std::snprintf(out, capacity,
	                     "ProcessListWalk: case %u - the actor %08X was taken out while the game walked the %s list%s; node %08X %s; "
	                     "called from%s",
	                     c.number, c.refId, c.walk, c.otherThread ? ", by another thread" : " and stood at its next node", c.node,
	                     c.mode == Mode::Fix ? "kept until the walk is over" : "freed (the game's own code)",
	                     callers);
}

}  // namespace ecf::list_walk
