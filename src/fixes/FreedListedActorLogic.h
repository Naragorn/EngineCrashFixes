#pragma once

// [Fixes] FreedListedActor: an actor that is destroyed while a process list still holds it is taken
// out of that list.
//
// What the game does (Oblivion 1.2.0.416): the process manager (0x00B3BD00) keeps every actor in
// one of four lists by its process level - high, middle high, middle low, low - and walks them each
// frame. MobileObject::~MobileObject 0x00659F90 takes the dying object out of one list only: the
// one its process names (0x00659FF8 - 0x0065A00D), and not at all when the reference is temporary
// (form flag 0x4000, tested at 0x00659FC5 - 0x00659FD5) or has no process (0x00659FF8 - 0x00659FFD).
// An actor that stands in another list than its process says, or a temporary one that was listed,
// stays in the list as a pointer to freed memory. The next walk calls through it.
//
// Seen: a flight round the Imperial City without any other plugin of this author
// (2026-12-11, cell 00005F93): ProcessLists::UpdateMiddleHighList 0x00674200 called through an
// actor of the middle-high list whose memory held text (a jump to 0x3030333A, return address
// 0x006744C2). The crashes of the same route in MemoryPool::Allocate 0x004025D2 and in a queued
// creature's finish fit a write through such a pointer; that is derived, not seen.
//
// The fix lets the destructor run and then looks through the four lists for the object. Found, it is
// taken out with the game's own ReferenceProcessList::RemoveReference 0x0067B320, which also clears
// the manager's two walk cursors when they stand on it. The probe only logs.
//
// Plain values only (FreedListedActorTest): addresses are 32-bit numbers, the memory behind a port.

#include <cstdint>
#include <cstdio>

namespace ecf::freed_actor {

enum class Mode : uint8_t { Off, Fix, Probe };

constexpr Mode ModeOf(int key) {
	return key == 1 ? Mode::Fix : key == 2 ? Mode::Probe : Mode::Off;
}

// MobileObject::~MobileObject: thiscall, no argument.
constexpr uint32_t kDestructor = 0x00659F90;
// push -1 / push 0x009C3C18: two whole instructions, nothing relative.
constexpr uint8_t kDestructorBytes[] = {0x6A, 0xFF, 0x68, 0x18, 0x3C, 0x9C, 0x00};
constexpr uint32_t kDisplacedLength = sizeof(kDestructorBytes);

constexpr uint32_t kProcessManager = 0x00B3BD00;  // mov ecx,0xB3BD00 at 0x00659FD8
// The four lists inside the manager; a list is its first node (item +0, next +4) and a tail pointer.
constexpr uint32_t kListOffsets[] = {0x68, 0x00, 0x0C, 0x18};
constexpr const char* kListNames[] = {"high", "middle high", "middle low", "low"};
constexpr uint32_t kListCount = 4;
constexpr uint32_t kNodeNextOffset = 0x04;
// ReferenceProcessList::RemoveReference(actor, startNode): thiscall, ret 8, found in al.
constexpr uint32_t kRemoveReference = 0x0067B320;
// TESDataHandler's pointer and its "clearing data" byte (0x00659FE2 - 0x00659FE8): set while a
// load or the exit throws everything away; the lists are emptied as a whole then.
constexpr uint32_t kDataHandlerPointer = 0x00B33A98;
constexpr uint32_t kClearingOffset = 0xCD4;

constexpr uint32_t kFormFlagsOffset = 0x08;
constexpr uint32_t kFormIdOffset = 0x0C;
constexpr uint32_t kBaseFormOffset = 0x1C;
constexpr uint32_t kProcessOffset = 0x58;  // mov ecx,[esi+0x58] at 0x00659FF8
constexpr uint32_t kFlagTemporary = 0x4000;

// A list longer than this is taken for one that does not end.
constexpr uint32_t kMostNodes = 1u << 20;

// Which of the four lists hold the object: bit i for kListOffsets[i]. Read: the dword at an address.
template <class Read>
uint32_t ListsHolding(uint32_t object, Read read) {
	uint32_t mask = 0;
	for (uint32_t i = 0; i < kListCount; ++i) {
		uint32_t node = kProcessManager + kListOffsets[i];
		for (uint32_t count = 0; node != 0 && count < kMostNodes; ++count) {
			if (read(node) == object) {
				mask |= 1u << i;
				break;
			}
			node = read(node + kNodeNextOffset);
		}
	}
	return mask;
}

// One case, for the log.
struct Case {
	uint32_t number = 0;
	Mode mode = Mode::Off;
	uint32_t object = 0;
	uint32_t refId = 0;
	uint32_t baseId = 0;
	uint32_t flags = 0;
	bool hadProcess = false;
	uint32_t lists = 0;     // ListsHolding's mask after the destructor ran
	bool otherThread = false;  // destroyed on another thread than the game's main one: logged, not taken out
};

inline int FormatCase(char* out, uint32_t capacity, const Case& c) {
	char lists[64] = "";
	uint32_t used = 0;
	for (uint32_t i = 0; i < kListCount; ++i) {
		if ((c.lists & (1u << i)) != 0 && used < sizeof(lists)) {
			used += static_cast<uint32_t>(
				std::snprintf(lists + used, sizeof(lists) - used, "%s%s", used != 0 ? ", " : "", kListNames[i]));
		}
	}
	const bool taken = c.mode == Mode::Fix && !c.otherThread;
	return std::snprintf(
		out, capacity,
		"FreedListedActor: case %u - the actor %08X (base %08X, at %08X, %s, %s) was destroyed while the %s "
		"process list still held it; %s",
		c.number, c.refId, c.baseId, c.object, (c.flags & kFlagTemporary) != 0 ? "temporary" : "not temporary",
		c.hadProcess ? "with a process" : "without a process", lists,
		taken ? "taken out of the list"
		      : c.otherThread ? "left in (destroyed on another thread than the game's main one)"
		                      : "left in (the probe changes nothing)");
}

}  // namespace ecf::freed_actor
