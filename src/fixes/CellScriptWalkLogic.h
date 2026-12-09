#pragma once

// [Fixes] CellScriptWalk: a cell's walk over its references' scripts goes on safely when a script
// changes the cell's list under it.
//
// What the game does (Oblivion 1.2.0.416, read in the instructions 0x004CB8C0 - 0x004CB974,
// TESObjectCELL::RunScripts): every frame, for every attached cell, it walks the cell's reference
// list (cell +0x48: a node is the reference at +0 and the next node at +4, the first node a part of
// the cell). For each node it reads the reference, then the next node (0x004CB8F3 - 0x004CB8F7),
// and only then runs the reference's script (TESObjectREFR::RunScript 0x004D7190 at 0x004CB933).
// When that script takes the next reference out of the cell (a delete, a move to another cell), the
// next node is unlinked and freed, and the walk goes on at the freed node: its first word is no
// reference any more, and the call through it (Get3D, the slot +0x154, at 0x004CB90A) is an access
// violation. The same happens when the script takes its own reference out and that one stood on the
// first node: the list pulls the second node's content into the first and frees the second - the
// very node the walk kept as its next.
//
// Seen as a crash at 0x004CB90A's call twice in OBNG's flights round the Imperial City
// (2026-12-09, the cell 00006051): the reference read from the node was freed memory, its first
// word a heap address near itself. That a script unlinked the node is derived from the instructions,
// not seen; the fix's log line says when it happens.
//
// The fix replaces the walk with the same sequence and one check more: after a script ran, the node
// the walk stands on must still hold its reference and its next. If not, the list is walked from
// the head to find where the reference is now, and the walk goes on behind it - or, when the
// reference is gone, at the head if that was its node (the head holds what followed) and nowhere
// else (the cell's other scripts run again the next frame).
//
// What it does not catch: a script that takes out both its own reference (not on the first node)
// and the next one, with a heap that leaves the freed node's two words as they were. The game's
// heaps write their own link into a freed block's first word, which the check sees.
//
// Plain values only (CellScriptWalkTest): addresses are 32-bit numbers, the memory behind a port.

#include <cstdint>
#include <cstdio>

namespace ecf::cell_walk {

enum class Mode : uint8_t { Off, Fix, Probe };

constexpr Mode ModeOf(int key) {
	return key == 1 ? Mode::Fix : key == 2 ? Mode::Probe : Mode::Off;
}

// TESObjectCELL::RunScripts(bIgnore3D, bIgnoreActors): thiscall, ret 8, the result in al.
constexpr uint32_t kRunScripts = 0x004CB8C0;
// The whole function, as the game has it: the replacement never calls it, so a patch another
// plugin made anywhere inside would be lost - the fix is made only when every byte is the game's.
constexpr uint8_t kRunScriptsBytes[] = {
	0x83, 0xEC, 0x08, 0x55, 0x8B, 0xE9, 0x57, 0x55, 0xB9, 0x80, 0x5C, 0xB3, 0x00, 0xC6, 0x44, 0x24,
	0x0F, 0x00, 0xE8, 0xC9, 0xB5, 0xFC, 0xFF, 0x8B, 0x0D, 0xC4, 0x33, 0xB3, 0x00, 0xE8, 0x9E, 0x13,
	0x22, 0x00, 0x8D, 0x7D, 0x48, 0x85, 0xFF, 0x89, 0x44, 0x24, 0x0C, 0x74, 0x71, 0x53, 0x8A, 0x5C,
	0x24, 0x18, 0x56, 0x8B, 0x37, 0x85, 0xF6, 0x8B, 0x7F, 0x04, 0x74, 0x55, 0x84, 0xDB, 0x75, 0x1A,
	0x8B, 0x06, 0x8B, 0x90, 0x54, 0x01, 0x00, 0x00, 0x8B, 0xCE, 0xFF, 0xD2, 0x85, 0xC0, 0x75, 0x0A,
	0x8B, 0x46, 0x08, 0xC1, 0xE8, 0x0B, 0xA8, 0x01, 0x74, 0x37, 0x8B, 0x16, 0x8B, 0x82, 0x90, 0x01,
	0x00, 0x00, 0x8B, 0xCE, 0xFF, 0xD0, 0x84, 0xC0, 0x74, 0x07, 0x80, 0x7C, 0x24, 0x20, 0x00, 0x75,
	0x20, 0x8B, 0xCE, 0xE8, 0x58, 0xB8, 0x00, 0x00, 0x84, 0xC0, 0x74, 0x04, 0x84, 0xDB, 0x74, 0x17,
	0x8B, 0x0D, 0xC4, 0x33, 0xB3, 0x00, 0xE8, 0x35, 0x13, 0x22, 0x00, 0x39, 0x44, 0x24, 0x14, 0x75,
	0x06, 0x85, 0xFF, 0x75, 0x9E, 0xEB, 0x05, 0xC6, 0x44, 0x24, 0x13, 0x01, 0x5E, 0x5B, 0x55, 0xB9,
	0x80, 0x5C, 0xB3, 0x00, 0xE8, 0xE7, 0xB5, 0xFC, 0xFF, 0x8A, 0x44, 0x24, 0x0B, 0x5F, 0x5D, 0x83,
	0xC4, 0x08, 0xC2, 0x08, 0x00,
};
static_assert(sizeof(kRunScriptsBytes) == 0xB5, "the walk is 0x004CB8C0 - 0x004CB974");
// sub esp,8 / push ebp / mov ebp,ecx: three whole instructions, nothing relative.
constexpr uint32_t kDisplacedLength = 6;

// The object lock the walk takes for its cell (0x004CB8C8 - 0x004CB8D2, 0x004CB95E - 0x004CB964):
// thiscall(lock, cell), ret 4.
constexpr uint32_t kObjectLock = 0x00B35C80;
constexpr uint32_t kLockEnter = 0x00496EA0;
constexpr uint32_t kLockLeave = 0x00496F50;
// The player, and a reference's parent cell (0x004CB8D7 - 0x004CB8DD: the call's body 0x006ECC80
// is "mov eax,[ecx+0x40]; ret").
constexpr uint32_t kPlayerPointer = 0x00B333C4;
constexpr uint32_t kParentCellOffset = 0x40;
constexpr uint32_t kCellListOffset = 0x48;  // 0x004CB8E2
constexpr uint32_t kNodeNextOffset = 0x04;  // 0x004CB8F7
constexpr uint32_t kGet3DSlot = 0x154;      // 0x004CB902
constexpr uint32_t kIsActorSlot = 0x190;    // 0x004CB91C
constexpr uint32_t kFormFlagsOffset = 0x08; // 0x004CB910
constexpr uint32_t kFlagDisabled = 0x800;   // shr 0xB, test 1 (0x004CB913 - 0x004CB916)
constexpr uint32_t kFormIdOffset = 0x0C;
// TESObjectREFR::RunScript: thiscall(ref), the result in al (0x004CB931 - 0x004CB938).
constexpr uint32_t kRunScript = 0x004D7190;

// A list longer than this, or a walk with more visits, is taken for a list that does not end.
constexpr uint32_t kMostNodes = 1u << 20;

// One visit: the node the walk stands on, and what it read there before the script ran.
struct Visit {
	uint32_t node = 0;
	uint32_t ref = 0;
	uint32_t next = 0;
};

enum class Change : uint8_t {
	None,          // the node still holds the reference and the same next
	NextChanged,   // the reference is on its node, the node's next is another
	Moved,         // the reference is on another node now
	SelfGoneHead,  // the reference is out of the list and stood on the head, which holds what followed
	SelfGone,      // the reference is out of the list, its node not the head
	Unreadable,    // the list could not be walked to its end
};

struct Recheck {
	Change change = Change::None;
	uint32_t next = 0;  // where a fixed walk goes on; 0 ends it
};

// The list after a visit's script ran. Port: ReadPair(address, &first, &second) - the two dwords at
// address, false when they cannot be read.
template <class Port>
Recheck After(Port& port, uint32_t head, const Visit& visit) {
	uint32_t item = 0;
	uint32_t next = 0;
	if (port.ReadPair(visit.node, &item, &next) && item == visit.ref && next == visit.next) {
		return {Change::None, visit.next};
	}
	uint32_t node = head;
	for (uint32_t count = 0; node != 0; ++count) {
		if (count == kMostNodes || !port.ReadPair(node, &item, &next)) {
			return {Change::Unreadable, 0};
		}
		if (item == visit.ref) {
			return {node == visit.node ? Change::NextChanged : Change::Moved, next};
		}
		node = next;
	}
	if (visit.node == head) {
		return {Change::SelfGoneHead, head};
	}
	return {Change::SelfGone, 0};
}

// TESObjectCELL::RunScripts over a port, call for call the game's sequence, with the check after
// each script. In the probe's mode the check only reports and the walk goes on as the game's.
// Port beyond After's: Lock(cell), Unlock(cell), PlayerCell(), Item(node), Next(node), Has3D(ref),
// Flags(ref), IsActor(ref), RunScript(ref), Report(cell, visit, recheck) - a change that sends the walk
// another way -, Harmless() - one that does not.
template <class Port>
bool Walk(Port& port, uint32_t cell, bool ignore3D, bool ignoreActors, Mode mode) {
	port.Lock(cell);
	const uint32_t startCell = port.PlayerCell();
	const uint32_t head = cell + kCellListOffset;
	bool quit = false;
	uint32_t node = head;
	for (uint32_t visits = 0; node != 0 && visits < kMostNodes; ++visits) {
		const Visit visit{node, port.Item(node), port.Next(node)};
		node = visit.next;
		if (visit.ref == 0) {
			continue;
		}
		if (!ignore3D && !port.Has3D(visit.ref) && (port.Flags(visit.ref) & kFlagDisabled) == 0) {
			continue;
		}
		if (port.IsActor(visit.ref) && ignoreActors) {
			continue;
		}
		const bool ran = port.RunScript(visit.ref);
		const Recheck recheck = After(port, head, visit);
		if (recheck.change != Change::None) {
			// Harmless when the walk's next node is the same either way (a reference put in at the head
			// while the walk stands on it): counted, not reported.
			if (recheck.next != visit.next) {
				port.Report(cell, visit, recheck);
			} else {
				port.Harmless();
			}
			if (mode == Mode::Fix) {
				node = recheck.next;
			}
		}
		if ((ran && !ignore3D) || port.PlayerCell() != startCell) {
			quit = true;
			break;
		}
	}
	port.Unlock(cell);
	return quit;
}

// One case, for the log.
struct Case {
	uint32_t number = 0;
	Mode mode = Mode::Off;
	Change change = Change::None;
	uint32_t cellId = 0;
	uint32_t ref = 0;
	uint32_t refId = 0;  // read after the script; 0 when the reference could not be read
	uint32_t node = 0;
	uint32_t next = 0;     // the next node read before the script
	uint32_t nextNow = 0;  // where the fixed walk goes on
	uint32_t harmless = 0; // changes so far that left the walk's way as it was
};

inline const char* Describe(Change change) {
	switch (change) {
	case Change::NextChanged: return "the node after it is another now (the next reference taken out, or one put in)";
	case Change::Moved: return "it stands on another node now (a reference put in, or the one before it taken out)";
	case Change::SelfGoneHead: return "it took itself out of the list, from the first node";
	case Change::SelfGone: return "it took itself out of the list";
	case Change::Unreadable: return "the list cannot be read to its end";
	default: return "nothing changed";
	}
}

inline int FormatCase(char* out, size_t capacity, const Case& c) {
	char what[96];
	if (c.mode != Mode::Fix) {
		std::snprintf(what, sizeof(what), "nothing changed (the probe): the walk goes on at %08X as the game's", c.next);
	} else if (c.nextNow == 0) {
		std::snprintf(what, sizeof(what), "the walk of this cell ends for this frame");
	} else {
		std::snprintf(what, sizeof(what), "the walk goes on at %08X, not at %08X", c.nextNow, c.next);
	}
	return std::snprintf(out, capacity,
	                     "Cell script walk: case %u - in cell %08X the script of %08X (reference at %08X, node %08X) "
	                     "changed the cell's list under the walk: %s; %s (%u harmless changes so far)",
	                     c.number, c.cellId, c.refId, c.ref, c.node, Describe(c.change), what, c.harmless);
}

}  // namespace ecf::cell_walk
