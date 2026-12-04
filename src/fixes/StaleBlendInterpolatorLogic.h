#pragma once

// [Fixes] StaleBlendInterpolator - a probe, no fix yet: the decisions over plain values.
// StaleBlendInterpolator.cpp makes the patch and reads the game's memory; StaleBlendInterpolatorTest
// covers every flow here.
//
// The crash it watches for (Windows, 2026-12-03, OBVR + OBNG): EXCEPTION_ACCESS_VIOLATION at 0x006C6E0E
// in NiControllerSequence::SetInterpsWeightAndTime 0x006C6DC0 (Crash Logger: "NiControllerSequence_
// UpdateControlledBlocks"), in the first frames after a save load. eax, an interp array item's
// m_pkBlendInterp, was 0x20093750 and held the text "Characters\_Male\onehandskill2attackleftpower.kf";
// the write through its +0x14 hit "hand".
//
// Read in Oblivion.exe 1.2.0.416 (2026-12-04):
// - 0x006C6DC0 is __thiscall(sequence, weight, ease spinner, time), ret 0xC. Its entry: push ecx;
//   push ebp; push edi; xor ebp,ebp; mov edi,ecx; cmp [edi+0Ch],ebp - the first five bytes are whole
//   instructions with nothing relative in them.
// - The sequence (Gamebryo 2.0 NiControllerSequence, tes4decomp-public): +0x08 its name, +0x0C the
//   item count, +0x14 the item array, +0x40 its owner NiControllerManager, +0x44 its state. An item is
//   0x10 bytes: +0 its interpolator, +4 its controller (a reference held), +8 the blend interpolator
//   (a raw pointer, no reference), +0xC the blend index. For every item with a blend interpolator the
//   function writes into the blend interpolator's own array (+0x14).
// - A time controller: +0x30 its target (an NiObjectNET; +0x08 the name, +0x1C the parent of an
//   NiAVObject), +0x3C the interpolator of a single-interpolator controller.
// - The seven blend interpolator classes and their vtables, checked against the MSVC type names in the
//   EXE (the complete object locator before each vtable): NiBlendTransformInterpolator 0x00A79E54 (0x30
//   bytes), NiBlendAccumTransformInterpolator 0x00A79584 (0x58), NiBlendBoolInterpolator 0x00A7C5B4
//   (0x34), NiBlendColorInterpolator 0x00A7C504 (0x44), NiBlendFloatInterpolator 0x00A7A49C (0x34),
//   NiBlendPoint3Interpolator 0x00A7C454 (0x40), NiBlendQuaternionInterpolator 0x00A7C3A4 (0x40).
//   NiBlendInterpolator itself is abstract; no other class in the EXE derives from it.
// - Derived from the memory pools (0x00402280 reserves each pool at the first free 16 MB-aligned
//   address, the pools made in a fixed order): 0x20093750 is a block of the 0x34-byte pool - the size of
//   a NiBlendFloat/BoolInterpolator, and of a 49-byte copy of that file name. So the item pointed at a
//   blend interpolator that was freed and whose block the game handed out again.
//
// Found with this probe (harness crash-fire-load 2026-12-04, OBVR's log and the probe's nine lines):
// the sequence was OBVR's spell orb ("SpecialIdle_Projectile" on its copy of Fireball.NIF, hung on the
// first-person "Bip01 L Hand"). A load's PlayerCharacter::Revert 0x0066CF80 runs Animation::Revert
// 0x00473AA0 on the first-person animation data, and Animation::ClearControllersInterpolators
// 0x00473120 sets every NiSingleInterpController's interpolator under the first-person root to none -
// the orb's too, while the orb's own sequence stayed active (verdict "the controller took another
// interpolator", each holding 00000000). Fixed in OBVR (orb-load-crash-1204): the orb is let go before
// that strip. The probe stays for any other model with its own sequences under a stripped root.
//
// What this probe is for: who freed a blend interpolator while an item still pointed at it.
// The probe runs at the function's entry, before the original, and changes nothing: for each item whose
// blend interpolator does not carry one of the seven vtables it writes one line - the sequence, its
// manager's model, the item, what the dead block reads now, the item's controller, the node it drives
// and whether that node is in the manager's model, and the interpolator the controller holds now. The
// verdict tells three stories apart: the controller swapped its interpolator (the old one freed), the
// item drives another model's controller (a clone that kept its source's pointer,
// NiControllerSequence::ProcessClone 0x006C7470 keeps the source's m_pkBlendInterp when the clone map
// has none), or the controller itself holds the dead one.
//
// Cost: the common path reads each item's pointer and the vtable it points at and compares it with
// seven constants - the same memory the original reads next.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace ecf::stale_blend {

constexpr uint32_t kSetInterps = 0x006C6DC0;
constexpr uint8_t kSetInterpsBytes[] = {0x51, 0x55, 0x57, 0x33, 0xED, 0x8B, 0xF9, 0x39, 0x6F, 0x0C};
constexpr uint32_t kDisplacedLength = 5;

constexpr uint32_t kSequenceNameOffset = 0x08;
constexpr uint32_t kSequenceCountOffset = 0x0C;
constexpr uint32_t kSequenceArrayOffset = 0x14;
constexpr uint32_t kSequenceOwnerOffset = 0x40;
constexpr uint32_t kSequenceStateOffset = 0x44;
constexpr uint32_t kItemStride = 0x10;
constexpr uint32_t kItemInterpolatorOffset = 0x00;
constexpr uint32_t kItemControllerOffset = 0x04;
constexpr uint32_t kItemBlendOffset = 0x08;
constexpr uint32_t kItemBlendIndexOffset = 0x0C;
constexpr uint32_t kControllerTargetOffset = 0x30;
constexpr uint32_t kControllerInterpolatorOffset = 0x3C;
constexpr uint32_t kObjectNameOffset = 0x08;
constexpr uint32_t kParentOffset = 0x1C;

// Transform, Float, AccumTransform, Bool, Point3, Quaternion, Color.
constexpr uint32_t kBlendVtables[] = {0x00A79E54, 0x00A7A49C, 0x00A79584, 0x00A7C5B4,
                                      0x00A7C454, 0x00A7C3A4, 0x00A7C504};

// The test in one load and one compare: bits 5 to 9 of the seven vtables are seven different numbers,
// so a vtable has one slot of a 32-slot table and is one of the seven when that slot holds it. An empty
// slot i holds (i ^ 1) << 5, a value whose own slot is i ^ 1 - nothing that looks there can equal it.
constexpr uint32_t kVtableShift = 5;
constexpr uint32_t kVtableSlots = 32;

constexpr uint32_t VtableSlot(uint32_t vtable) {
	return (vtable >> kVtableShift) & (kVtableSlots - 1);
}

struct VtableTable {
	uint32_t slots[kVtableSlots];
};

constexpr VtableTable MakeVtableTable() {
	VtableTable t{};
	for (uint32_t i = 0; i < kVtableSlots; ++i) {
		t.slots[i] = (i ^ 1u) << kVtableShift;
	}
	for (uint32_t v : kBlendVtables) {
		t.slots[VtableSlot(v)] = v;
	}
	return t;
}

constexpr VtableTable kVtableTable = MakeVtableTable();

// Whether the seven take seven slots (checked at compile time, and by the test).
constexpr bool VtableSlotsDistinct() {
	for (uint32_t i = 0; i < 7; ++i) {
		for (uint32_t j = i + 1; j < 7; ++j) {
			if (VtableSlot(kBlendVtables[i]) == VtableSlot(kBlendVtables[j])) {
				return false;
			}
		}
	}
	return true;
}
static_assert(VtableSlotsDistinct(), "two blend vtables share a slot: pick another shift");

// Items past this many are not scanned (a character's KF sequence has some 60 to 80).
constexpr uint32_t kScanCap = 1024;
constexpr uint32_t kNone = 0xFFFFFFFFu;
// How far up a controller's target is followed looking for the manager's model.
constexpr uint32_t kParentDepth = 64;
// The cases remembered so that one stale item is logged once, not every frame.
constexpr uint32_t kSeenSlots = 8;

inline bool IsBlendVtable(uint32_t vtable) {
	return kVtableTable.slots[VtableSlot(vtable)] == vtable;
}

// The first item from `from` on whose blend interpolator is set and reads none of the seven vtables;
// kNone when there is none. `read(address)` gives the dword there (the caller runs this under an
// exception handler; nothing here keeps track for a fault, to keep the loop to two reads and a compare).
template <class Read>
uint32_t NextStale(uint32_t array, uint32_t count, uint32_t from, const Read& read) {
	const uint32_t n = count < kScanCap ? count : kScanCap;
	for (uint32_t i = from; i < n; ++i) {
		const uint32_t blend = read(array + i * kItemStride + kItemBlendOffset);
		if (blend != 0 && !IsBlendVtable(read(blend))) {
			return i;
		}
	}
	return kNone;
}

// After NextStale faulted: the first item from `from` on whose blend pointer or block cannot be read,
// each read through `tryRead(address, &out)`; kNone when every one reads now.
template <class TryRead>
uint32_t FaultingItem(uint32_t array, uint32_t count, uint32_t from, const TryRead& tryRead) {
	const uint32_t n = count < kScanCap ? count : kScanCap;
	for (uint32_t i = from; i < n; ++i) {
		uint32_t blend = 0;
		uint32_t vtable = 0;
		if (!tryRead(array + i * kItemStride + kItemBlendOffset, &blend) || (blend != 0 && !tryRead(blend, &vtable))) {
			return i;
		}
	}
	return kNone;
}

// [Fixes] StaleBlendInterpolator: 0 off, 2 the probe. There is no fix yet: 1 runs the probe as well,
// and the install line says so.
enum class Mode : uint8_t { Off, Probe };

inline Mode ModeOf(int value) {
	return value == 1 || value == 2 ? Mode::Probe : Mode::Off;
}

inline bool FixAsked(int value) {
	return value == 1;
}

enum class Reach : uint8_t { Yes, No, Unknown };

// Whether `node` is `root` or lies under it, following the parents. `tryRead(address, &out)` is false
// when the address cannot be read. Unknown without a node or a root, on a read that fails, or past
// kParentDepth (a loop).
template <class TryRead>
Reach Reaches(uint32_t node, uint32_t root, const TryRead& tryRead) {
	if (node == 0 || root == 0) {
		return Reach::Unknown;
	}
	for (uint32_t depth = 0; depth < kParentDepth; ++depth) {
		if (node == root) {
			return Reach::Yes;
		}
		uint32_t parent = 0;
		if (!tryRead(node + kParentOffset, &parent)) {
			return Reach::Unknown;
		}
		if (parent == 0) {
			return Reach::No;
		}
		node = parent;
	}
	return Reach::Unknown;
}

// Whether an object of this class has a parent at +0x1C: a scene object does, a property (the target
// of an alpha, material or texture controller) does not, and a class not known is not walked.
inline bool HasParentChain(const char* className) {
	return className != nullptr && className[0] != '\0' && std::strstr(className, "Property") == nullptr;
}

// What the stale item's controller says about who freed the blend interpolator.
enum class Verdict : uint8_t {
	NoController,       // the item's controller cannot be read: nothing to tell
	OtherModel,         // the controller drives a node outside the manager's model
	Swapped,            // the controller holds another interpolator now
	ControllerHoldsIt,  // the controller holds the dead one itself
};

struct Facts {
	bool controllerRead = false;
	uint32_t blend = 0;
	uint32_t controllerInterp = 0;
	Reach targetUnderOwner = Reach::Unknown;
};

inline Verdict Judge(const Facts& f) {
	if (!f.controllerRead) {
		return Verdict::NoController;
	}
	if (f.targetUnderOwner == Reach::No) {
		return Verdict::OtherModel;
	}
	return f.controllerInterp != f.blend ? Verdict::Swapped : Verdict::ControllerHoldsIt;
}

inline const char* VerdictWords(Verdict verdict) {
	switch (verdict) {
		case Verdict::NoController:
			return "the item's controller cannot tell who freed it";
		case Verdict::OtherModel:
			return "the item drives another model's controller: a copy that kept its source's pointer";
		case Verdict::Swapped:
			return "the controller took another interpolator: the item's was let go and freed";
		case Verdict::ControllerHoldsIt:
			return "the controller holds the dead interpolator itself: the controller is stale too";
	}
	return "?";
}

// One stale item is logged once while it stays among the last kSeenSlots cases.
class Seen {
public:
	bool First(uint32_t sequence, uint32_t index) {
		for (const Slot& s : slots_) {
			if (s.used && s.sequence == sequence && s.index == index) {
				return false;
			}
		}
		slots_[next_] = {sequence, index, true};
		next_ = (next_ + 1) % kSeenSlots;
		return true;
	}

private:
	struct Slot {
		uint32_t sequence;
		uint32_t index;
		bool used;
	};
	Slot slots_[kSeenSlots] = {};
	uint32_t next_ = 0;
};

// Whether the text is an MSVC type name of a class or a struct (".?AV" or ".?AU").
inline bool IsTypeName(const char* raw) {
	return raw != nullptr && (std::strncmp(raw, ".?AV", 4) == 0 || std::strncmp(raw, ".?AU", 4) == 0);
}

// The class in an MSVC type name (".?AVNiNode@@" -> "NiNode"), cut to fit `out`; "no class name" when
// the text is none.
inline const char* ClassFromTypeName(const char* raw, char* out, size_t capacity) {
	static const char kNoName[] = "no class name";
	const char* begin = IsTypeName(raw) ? raw + 4 : nullptr;
	if (begin == nullptr || *begin == '\0' || capacity == 0) {
		return kNoName;
	}
	size_t n = 0;
	while (begin[n] != '\0' && begin[n] != '@' && n + 1 < capacity) {
		out[n] = begin[n];
		++n;
	}
	out[n] = '\0';
	return out;
}

constexpr size_t kNameBytes = 64;

// One stale item as the log tells it. Names are copied out of the game's memory by the caller.
struct Case {
	uint32_t sequence = 0;
	char sequenceName[kNameBytes] = "";
	int state = -1;
	uint32_t owner = 0;
	char ownerTargetName[kNameBytes] = "";
	uint32_t index = 0;
	uint32_t count = 0;
	uint32_t blendIndex = 0;
	uint32_t interpolator = 0;  // the item's own (+0)
	uint32_t blend = 0;
	bool blendRead = false;
	uint32_t blendVtable = 0;
	char blendClass[kNameBytes] = "";
	uint32_t controller = 0;
	bool controllerRead = false;
	char controllerClass[kNameBytes] = "";
	uint32_t target = 0;
	char targetName[kNameBytes] = "";
	Reach targetUnderOwner = Reach::Unknown;
	uint32_t controllerInterp = 0;
	char controllerInterpClass[kNameBytes] = "";
	Verdict verdict = Verdict::NoController;
	uint32_t number = 0;
};

inline const char* ReachWords(Reach reach) {
	return reach == Reach::Yes ? "under the manager's model"
	       : reach == Reach::No ? "outside the manager's model"
	                            : "its place not known";
}

// The line for a case (without a line end), cut to fit; the length snprintf reports, or negative.
inline int FormatCase(char* out, size_t capacity, const Case& c) {
	char blend[160];
	if (c.blendRead) {
		std::snprintf(blend, sizeof(blend), "%08X reads vtable %08X (%s), none of the seven NiBlend*Interpolator ones",
		              c.blend, c.blendVtable, c.blendClass);
	} else {
		std::snprintf(blend, sizeof(blend), "%08X cannot be read", c.blend);
	}
	char controller[320];
	if (c.controllerRead) {
		std::snprintf(controller, sizeof(controller), "%08X (%s) on %08X \"%s\" (%s), holding interpolator %08X (%s)",
		              c.controller, c.controllerClass, c.target, c.targetName, ReachWords(c.targetUnderOwner),
		              c.controllerInterp, c.controllerInterpClass);
	} else {
		std::snprintf(controller, sizeof(controller), "%08X cannot be read", c.controller);
	}
	return std::snprintf(out, capacity,
	                     "Stale blend interpolator (probe): sequence %08X \"%s\" (state %d) of manager %08X on \"%s\" - "
	                     "item %u of %u (blend index %u, interpolator %08X): its blend interpolator %s; the item's "
	                     "controller %s - %s; the game's code runs on (case %u)",
	                     c.sequence, c.sequenceName, c.state, c.owner, c.ownerTargetName, c.index, c.count, c.blendIndex,
	                     c.interpolator, blend, controller, VerdictWords(c.verdict), c.number);
}

// The line for a sequence whose item count or array cannot be read.
inline int FormatUnreadableSequence(char* out, size_t capacity, uint32_t sequence, uint32_t number) {
	return std::snprintf(out, capacity,
	                     "Stale blend interpolator (probe): sequence %08X cannot be read (its item count or array); the "
	                     "game's code runs on (case %u)",
	                     sequence, number);
}

}  // namespace ecf::stale_blend
