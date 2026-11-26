#pragma once

// [Fixes] StaleActionSequence - the decisions over plain values. StaleActionSequence.cpp makes the
// patch and reads the game's memory; StaleActionSequenceTest covers every flow here.
//
// Read in Oblivion.exe 1.2.0.416 (2026-11-26; the same bytes in the Steam build with and without the
// 4 GB patch):
// - A HighProcess keeps the actor's current action at +0x1F4 (SInt16, -1 = none) and the animation
//   sequence that plays it at +0x1F8 (a BSAnimGroupSequence). Both are written by its
//   SetCurrentAction 0x00628220 (vtable 0x00A71814, slot +0x2D8: the two fields and nothing else - no
//   reference count, ret 8), by its constructor (-1 and 0) and by the save loader (an index + 5 at
//   0x0063F378, turned into the sequence at 0x00458FFC). Actor::SetAnimAction 0x005EFFD0 calls the
//   setter. The engine's own reset is SetCurrentAction(-1, 0) through that slot (0x005F8523).
// - The animation data that owns the sequences hangs at process +0x17C. MiddleHighProcess::
//   SetAnimData 0x0064FFF0 replaces it: when the old data is not the new one, it destroys the old
//   (0x00475B60 lets go of its controller manager, and with it of the sequences; a sequence is a
//   0x6C-byte block, 0x00474355) and frees it. It never touches +0x1F4 or +0x1F8.
// - Its callers: TESObjectREFR::SetAnimData 0x004D83B0, from the animation set up 0x004E3490 (first
//   with none, then with a new 0xDC-byte data), and the 3D's unload in TESObjectREFR::Set3D
//   0x004E0F80 (with none, at 0x004E123D).
// - So an actor whose 3D or animations are dropped or rebuilt in the middle of an action keeps +0x1F8
//   pointing at a freed sequence until its next SetAnimAction. The actor's cast check 0x005F43E0,
//   called from 0x005FAAE0 on every update, reads that sequence's group (+0x68) whenever the actor
//   has a spell chosen (process +0x144). Once the memory pools' purge has given the freed block's
//   page back, that read crashes the game at 0x005F4406.
// - A MiddleHighProcess (0x18C bytes, vtable 0x00A72684) has no such fields: +0x1F4 lies past its
//   end, and its slot +0x2D8 is `ret 8`. Only a HighProcess (0x2EC bytes) is touched.
//
// The fix: at SetAnimData's entry, when a HighProcess's animation data is about to change while
// +0x1F8 holds a sequence that is not the new data's (nor the player's first-person data's), the
// action is reset to none through slot +0x2D8, as the engine's own reset does. That happens before
// the original runs, so the field never points at freed memory, and the old data is still there to
// say whether the sequence was its own.

#include <cstdint>
#include <cstdio>

namespace ecf::stale_action {

// The patch site, and the bytes checked there before anything is written: SetAnimData's first
// instructions up to its read of +0x17C - push ebx; mov ebx,[esp+8]; push esi; push edi;
// mov edi,ecx; mov esi,[edi+17Ch]. The first five bytes (push ebx; mov ebx,[esp+8]: whole
// instructions, nothing relative) are moved into the trampoline.
constexpr uint32_t kSetAnimData = 0x0064FFF0;
constexpr uint8_t kSetAnimDataBytes[] = {0x53, 0x8B, 0x5C, 0x24, 0x08, 0x56, 0x57, 0x8B,
                                         0xF9, 0x8B, 0xB7, 0x7C, 0x01, 0x00, 0x00};
constexpr uint32_t kDisplacedLength = 5;

constexpr uint32_t kHighProcessVtable = 0x00A71814;
constexpr uint32_t kProcessAnimDataOffset = 0x17C;
constexpr uint32_t kActionOffset = 0x1F4;
constexpr uint32_t kSequenceOffset = 0x1F8;
constexpr uint32_t kSetCurrentActionSlot = 0x2D8;
// Below this, +0x1F8 holds the save loader's index + 5, not a pointer (0x0063F378): left alone.
constexpr uint32_t kLoadIndexCeiling = 0x10000;

// An animation data's own sequences, as its destructor 0x00475B60 walks them: five slots at +0xA0,
// and its controller manager (+0x98) with its list at +0x4C and the list's count at +0x54.
constexpr uint32_t kDataSlotsOffset = 0xA0;
constexpr uint32_t kDataSlotCount = 5;
constexpr uint32_t kDataManagerOffset = 0x98;
constexpr uint32_t kManagerListOffset = 0x4C;
constexpr uint32_t kManagerCountOffset = 0x54;
// An NPC has some 300 animation files; a list longer than this is not read as one.
constexpr uint32_t kManagerScanCap = 4096;
constexpr uint32_t kSequenceGroupOffset = 0x68;  // its TESAnimGroup
constexpr uint32_t kGroupCodeOffset = 0x08;      // the group's code, a byte

// The player (the pointer at 0x00B333C4) has a second, first-person animation data at +0x5CC
// (PlayerCharacter::GetAnimData 0x0065D750). Its action may play one of those sequences, which a
// change of the third-person data does not free.
constexpr uint32_t kPlayerPointer = 0x00B333C4;
constexpr uint32_t kPlayerFirstPersonDataOffset = 0x5CC;
constexpr uint32_t kRefProcessOffset = 0x58;
constexpr uint32_t kRefBaseFormOffset = 0x1C;
constexpr uint32_t kFormIdOffset = 0x0C;

// The two callers that hold the reference in a register when they call (read): TESObjectREFR::
// SetAnimData keeps it in esi (mov ecx,[esi+58h] ... call at 0x004D83F8), Set3D's unload in ebp
// (mov ecx,[ebp+58h] ... call at 0x004E123D). The bytes from that mov to the call are checked at
// each use, so a call site another plugin has changed is not trusted for the log's name.
enum class RefRegister : uint8_t { Esi, Ebp };

struct CallerSite {
	uint32_t returnAddress;
	uint32_t windowStart;
	const uint8_t* window;
	uint32_t windowLength;
	RefRegister reg;
};

constexpr uint8_t kRefSetAnimDataWindow[] = {0x8B, 0x4E, 0x58, 0x85, 0xC9, 0x74, 0x0D,
                                             0x57, 0xE8, 0xF3, 0x7B, 0x17, 0x00};
constexpr uint8_t kSet3DUnloadWindow[] = {0x8B, 0x4D, 0x58, 0x85, 0xC9, 0x74, 0x09,
                                          0x6A, 0x00, 0xE8, 0xAE, 0xED, 0x16, 0x00};
constexpr CallerSite kCallers[] = {
	{0x004D83FD, 0x004D83F0, kRefSetAnimDataWindow, sizeof(kRefSetAnimDataWindow), RefRegister::Esi},
	{0x004E1242, 0x004E1234, kSet3DUnloadWindow, sizeof(kSet3DUnloadWindow), RefRegister::Ebp},
};

// The known caller a return address belongs to, or null.
inline const CallerSite* CallerAt(uint32_t returnAddress) {
	for (const CallerSite& site : kCallers) {
		if (site.returnAddress == returnAddress) {
			return &site;
		}
	}
	return nullptr;
}

// [Fixes] StaleActionSequence: 0 off, 1 fixed, 2 the probe (it logs each case and changes nothing).
enum class Mode : uint8_t { Off = 0, Fix = 1, Probe = 2 };

inline Mode ModeOf(int value) {
	return value == 1 ? Mode::Fix : value == 2 ? Mode::Probe : Mode::Off;
}

// What one call of SetAnimData finds, read before the original runs.
struct Facts {
	bool highProcess = false;
	uint32_t oldData = 0;
	uint32_t newData = 0;
	uint32_t sequence = 0;            // +0x1F8
	bool ownedByOld = false;          // one of the old data's sequences: freed with it
	bool ownedByNew = false;          // one of the new data's
	bool ownedByFirstPerson = false;  // one of the player's first-person data's
};

enum class Verdict : uint8_t {
	NotHighProcess,  // no action fields at all
	SameData,        // the original changes nothing
	NoSequence,
	LoadIndex,       // the save loader's index + 5, resolved later by the loader
	OwnedElsewhere,  // the new data's, or the player's first-person data's: stays valid
	FreedWithOld,    // the old data's: freed by this very call
	AlreadyStale,    // none of the actor's data's: freed before this call
};

inline Verdict Judge(const Facts& f) {
	if (!f.highProcess) {
		return Verdict::NotHighProcess;
	}
	if (f.oldData == f.newData) {
		return Verdict::SameData;
	}
	if (f.sequence == 0) {
		return Verdict::NoSequence;
	}
	if (f.sequence < kLoadIndexCeiling) {
		return Verdict::LoadIndex;
	}
	if (f.ownedByNew || f.ownedByFirstPerson) {
		return Verdict::OwnedElsewhere;
	}
	return f.ownedByOld ? Verdict::FreedWithOld : Verdict::AlreadyStale;
}

enum class Act : uint8_t { Leave, Reset, Report };

inline Act ActFor(Mode mode, Verdict verdict) {
	const bool stale = verdict == Verdict::FreedWithOld || verdict == Verdict::AlreadyStale;
	if (!stale || mode == Mode::Off) {
		return Act::Leave;
	}
	return mode == Mode::Fix ? Act::Reset : Act::Report;
}

// Whether `sequence` is one of a data's: in its five slots or in its manager's list (null when it
// has no manager; the count capped at kManagerScanCap).
inline bool Owns(const uint32_t slots[kDataSlotCount], const uint32_t* list, uint32_t count, uint32_t sequence) {
	if (sequence == 0) {
		return false;
	}
	for (uint32_t i = 0; i < kDataSlotCount; ++i) {
		if (slots[i] == sequence) {
			return true;
		}
	}
	if (list == nullptr) {
		return false;
	}
	const uint32_t n = count < kManagerScanCap ? count : kManagerScanCap;
	for (uint32_t i = 0; i < n; ++i) {
		if (list[i] == sequence) {
			return true;
		}
	}
	return false;
}

// What the change does to the actor's animations, for the log.
inline const char* ChangeKind(uint32_t oldData, uint32_t newData) {
	if (newData == 0) {
		return "its animations dropped";
	}
	if (oldData == 0) {
		return "new animations attached";
	}
	return "its animations replaced";
}

// An animation group's name (xOBSE NiNodes.h TESAnimGroup, 0 to 42), or null past the end.
inline const char* GroupName(int code) {
	static const char* const kNames[] = {
		"Idle", "DynamicIdle", "SpecialIdle", "Forward", "Backward", "Left", "Right", "FastForward",
		"FastBackward", "FastLeft", "FastRight", "DodgeForward", "DodgeBack", "DodgeLeft", "DodgeRight",
		"TurnLeft", "TurnRight", "Equip", "Unequip", "AttackBow", "AttackLeft", "AttackRight",
		"AttackPower", "AttackForwardPower", "AttackBackPower", "AttackLeftPower", "AttackRightPower",
		"BlockIdle", "BlockHit", "BlockAttack", "Recoil", "Stagger", "Death", "TorchIdle", "CastSelf",
		"CastTouch", "CastTarget", "CastSelfAlt", "CastTouchAlt", "CastTargetAlt", "JumpStart",
		"JumpLoop", "JumpLand"};
	return code >= 0 && code < static_cast<int>(sizeof(kNames) / sizeof(kNames[0])) ? kNames[code] : nullptr;
}

// One case as the log tells it.
struct Case {
	Act act = Act::Leave;
	Verdict verdict = Verdict::AlreadyStale;
	bool refKnown = false;
	uint32_t refId = 0;
	uint32_t baseId = 0;
	uint32_t caller = 0;  // the return address into the caller
	uint32_t oldData = 0;
	uint32_t newData = 0;
	int action = -1;
	uint32_t sequence = 0;
	int group = -1;      // the sequence's group code, read only while the sequence was alive
	uint32_t after = 0;  // +0x1F8 after the original ran
	uint32_t number = 0;  // the how-many-th case of this session
};

// The log line for a case (without a line end); the length written, or a negative value.
inline int FormatCase(char* out, size_t capacity, const Case& c) {
	char who[64];
	if (c.refKnown) {
		std::snprintf(who, sizeof(who), "actor %08X (base %08X)", c.refId, c.baseId);
	} else {
		std::snprintf(who, sizeof(who), "an actor (its reference not known)");
	}
	char data[64];
	std::snprintf(data, sizeof(data), "%08X -> %08X", c.oldData, c.newData);
	char group[48] = "";
	if (c.group >= 0) {
		const char* name = GroupName(c.group);
		if (name != nullptr) {
			std::snprintf(group, sizeof(group), ", group %d %s", c.group, name);
		} else {
			std::snprintf(group, sizeof(group), ", group %d", c.group);
		}
	}
	const char* whose = c.verdict == Verdict::FreedWithOld ? "the old animations'" : "already freed before";
	const char* mode = c.act == Act::Reset ? "fixed" : "probe";
	if (c.act == Act::Reset) {
		return std::snprintf(out, capacity,
		                     "Stale action sequence (%s): %s, %s (animation data %s, caller %08X) in the middle "
		                     "of action %d with sequence %08X (%s%s) - action reset to none before the change; "
		                     "afterwards the sequence reads %08X (case %u)",
		                     mode, who, ChangeKind(c.oldData, c.newData), data, c.caller, c.action, c.sequence, whose,
		                     group, c.after, c.number);
	}
	return std::snprintf(out, capacity,
	                     "Stale action sequence (%s): %s, %s (animation data %s, caller %08X) in the middle of "
	                     "action %d with sequence %08X (%s%s) - left as it was; afterwards the sequence reads %08X%s "
	                     "(case %u)",
	                     mode, who, ChangeKind(c.oldData, c.newData), data, c.caller, c.action, c.sequence, whose,
	                     group, c.after, c.after == c.sequence ? ", a sequence that no longer exists" : "", c.number);
}

// [Diagnostics] StaleActionSequenceTrace: every change of a HighProcess's animation data, whatever its
// action held - to see in the game what the fix sees.
inline const char* VerdictWords(Verdict verdict) {
	switch (verdict) {
		case Verdict::NotHighProcess:
			return "not a high process";
		case Verdict::SameData:
			return "no change";
		case Verdict::NoSequence:
			return "no sequence";
		case Verdict::LoadIndex:
			return "the save loader's index - left";
		case Verdict::OwnedElsewhere:
			return "the new or the first-person animations' - left";
		case Verdict::FreedWithOld:
			return "the old animations' - stale after this change";
		case Verdict::AlreadyStale:
			return "freed before - stale already";
	}
	return "?";
}

// The trace's line for a change (Case's act and after are not used).
inline int FormatTrace(char* out, size_t capacity, const Case& c) {
	char who[64];
	if (c.refKnown) {
		std::snprintf(who, sizeof(who), "actor %08X (base %08X)", c.refId, c.baseId);
	} else {
		std::snprintf(who, sizeof(who), "an actor (its reference not known)");
	}
	char group[48] = "";
	if (c.group >= 0) {
		const char* name = GroupName(c.group);
		if (name != nullptr) {
			std::snprintf(group, sizeof(group), " (group %d %s)", c.group, name);
		} else {
			std::snprintf(group, sizeof(group), " (group %d)", c.group);
		}
	}
	return std::snprintf(out, capacity,
	                     "Stale action sequence trace: %s, %s (animation data %08X -> %08X, caller %08X): action %d, "
	                     "sequence %08X%s - %s",
	                     who, ChangeKind(c.oldData, c.newData), c.oldData, c.newData, c.caller, c.action, c.sequence,
	                     group, VerdictWords(c.verdict));
}

}  // namespace ecf::stale_action
