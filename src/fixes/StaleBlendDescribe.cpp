#include "fixes/StaleBlendDescribe.h"

#include <cstring>

namespace ecf::stale_blend {
namespace {

struct TryReadFn {
	bool operator()(UInt32 address, UInt32* out) const { return TryRead32(address, out); }
};

UInt32 ReadOr0(UInt32 address) {
	UInt32 value = 0;
	return TryRead32(address, &value) ? value : 0;
}

void Copy(char* out, size_t capacity, const char* text) {
	std::strncpy(out, text, capacity - 1);
	out[capacity - 1] = '\0';
}

// The class whose vtable this is; "no class name" when unknown.
void ClassOfVtable(UInt32 vtable, char* out, size_t capacity) {
	char raw[kNameBytes];
	TryTypeName(vtable, raw, sizeof(raw));
	char name[kNameBytes];
	Copy(out, capacity, ClassFromTypeName(raw, name, sizeof(name)));
}

// The class of the object at `object`; "no class name" when unknown or none.
void ClassOf(UInt32 object, char* out, size_t capacity) {
	ClassOfVtable(object != 0 ? ReadOr0(object) : 0, out, capacity);
}

// The name an NiObjectNET carries at +0x08, "" when none or unreadable.
void NameOf(UInt32 object, char* out, UInt32 capacity) {
	TryCopyString(object != 0 ? ReadOr0(object + kObjectNameOffset) : 0, out, capacity);
}

}  // namespace

void Describe(UInt32 sequence, const ScanResult& scan, Case& c) {
	c.sequence = sequence;
	NameOf(sequence, c.sequenceName, sizeof(c.sequenceName));
	c.state = static_cast<int>(ReadOr0(sequence + kSequenceStateOffset));
	c.owner = ReadOr0(sequence + kSequenceOwnerOffset);
	const UInt32 ownerTarget = c.owner != 0 ? ReadOr0(c.owner + kControllerTargetOffset) : 0;
	NameOf(ownerTarget, c.ownerTargetName, sizeof(c.ownerTargetName));
	c.index = scan.index;
	c.count = scan.count;
	const UInt32 item = ReadOr0(sequence + kSequenceArrayOffset) + scan.index * kItemStride;
	c.interpolator = ReadOr0(item + kItemInterpolatorOffset);
	c.blendIndex = ReadOr0(item + kItemBlendIndexOffset) & 0xFF;
	c.blend = ReadOr0(item + kItemBlendOffset);
	c.blendRead = !scan.unreadable && c.blend != 0 && TryRead32(c.blend, &c.blendVtable);
	if (c.blendRead) {
		ClassOfVtable(c.blendVtable, c.blendClass, sizeof(c.blendClass));
	}
	c.controller = ReadOr0(item + kItemControllerOffset);
	c.controllerRead = c.controller != 0 && TryRead32(c.controller + kControllerInterpolatorOffset, &c.controllerInterp);
	if (c.controllerRead) {
		ClassOf(c.controller, c.controllerClass, sizeof(c.controllerClass));
		ClassOf(c.controllerInterp, c.controllerInterpClass, sizeof(c.controllerInterpClass));
		c.target = ReadOr0(c.controller + kControllerTargetOffset);
		NameOf(c.target, c.targetName, sizeof(c.targetName));
		// The walk only for a target whose class is known to have a parent (a property has none).
		char rawType[kNameBytes];
		TryTypeName(c.target != 0 ? ReadOr0(c.target) : 0, rawType, sizeof(rawType));
		char targetClass[kNameBytes];
		const bool named = IsTypeName(rawType);
		const char* cls = named ? ClassFromTypeName(rawType, targetClass, sizeof(targetClass)) : nullptr;
		c.targetUnderOwner = HasParentChain(cls) ? Reaches(c.target, ownerTarget, TryReadFn{}) : Reach::Unknown;
	}
	Facts f;
	f.controllerRead = c.controllerRead;
	f.blend = c.blend;
	f.controllerInterp = c.controllerInterp;
	f.targetUnderOwner = c.targetUnderOwner;
	c.verdict = Judge(f);
}

}  // namespace ecf::stale_blend
