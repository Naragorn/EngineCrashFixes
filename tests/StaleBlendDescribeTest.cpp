// StaleBlendDescribe.cpp's every flow against fake engine objects in this process (Windows only: the
// class names come from MSVC type information, the faults from pages that are never committed): a
// swapped interpolator, a controller that holds the dead one, a controller on another model's node, a
// property as the target, an unreadable controller, an unreadable block, and a sequence without owner.

#include <windows.h>

#include <cstdio>
#include <cstring>

#include "fixes/StaleBlendDescribe.h"

namespace {

using namespace ecf;
using namespace ecf::stale_blend;

int g_failures = 0;

void Check(bool condition, const char* what) {
	std::printf("  %s  %s\n", condition ? "ok  " : "FAIL", what);
	if (!condition) {
		++g_failures;
	}
}

UInt32 Hole() {
	static void* hole = VirtualAlloc(nullptr, 0x1000, MEM_RESERVE, PAGE_NOACCESS);
	return reinterpret_cast<UInt32>(hole);
}

// Classes named as the engine's, only for their type names.
struct NiNode {
	virtual ~NiNode() = default;
};
struct NiAlphaController {
	virtual ~NiAlphaController() = default;
};
struct NiMaterialProperty {
	virtual ~NiMaterialProperty() = default;
};
struct NiBlendFloatInterpolator {
	virtual ~NiBlendFloatInterpolator() = default;
};

template <class T>
UInt32 VtableOf() {
	static T object;
	return *reinterpret_cast<const UInt32*>(&object);
}

UInt32 Address(const void* p) {
	return reinterpret_cast<UInt32>(p);
}

struct World {
	UInt32 magicNode[0x40 / 4] = {};
	UInt32 root[0x40 / 4] = {};
	UInt32 flame[0x40 / 4] = {};
	UInt32 stranger[0x40 / 4] = {};
	UInt32 property[0x40 / 4] = {};
	UInt32 owner[0x40 / 4] = {};
	UInt32 controller[0x40 / 4] = {};
	UInt32 otherInterp[0x34 / 4] = {};
	char deadBlock[0x34] = "Characters\\_Male\\onehandskill2attackleftpower.kf";
	UInt32 items[6 * kItemStride / 4] = {};
	UInt32 sequence[0x70 / 4] = {};

	World() {
		magicNode[0] = VtableOf<NiNode>();
		magicNode[kObjectNameOffset / 4] = Address("magicNode");
		root[0] = VtableOf<NiNode>();
		root[kObjectNameOffset / 4] = Address("BASE MagicEffects\\Fireball.NIF");
		root[kParentOffset / 4] = Address(magicNode);
		flame[0] = VtableOf<NiNode>();
		flame[kObjectNameOffset / 4] = Address("Flame");
		flame[kParentOffset / 4] = Address(root);
		stranger[0] = VtableOf<NiNode>();
		stranger[kObjectNameOffset / 4] = Address("Flame");
		property[0] = VtableOf<NiMaterialProperty>();
		property[kParentOffset / 4] = Address(root);  // a property's +0x1C is no parent: never followed
		owner[kControllerTargetOffset / 4] = Address(root);
		otherInterp[0] = VtableOf<NiBlendFloatInterpolator>();
		controller[0] = VtableOf<NiAlphaController>();
		controller[kControllerTargetOffset / 4] = Address(flame);
		controller[kControllerInterpolatorOffset / 4] = Address(otherInterp);
		items[(4 * kItemStride + kItemInterpolatorOffset) / 4] = 0x1E001000;
		items[(4 * kItemStride + kItemControllerOffset) / 4] = Address(controller);
		items[(4 * kItemStride + kItemBlendOffset) / 4] = Address(deadBlock);
		items[(4 * kItemStride + kItemBlendIndexOffset) / 4] = 0xFF00;  // index 0, the priority byte beside it
		sequence[kObjectNameOffset / 4] = Address("SpecialIdle_Cast");
		sequence[kSequenceCountOffset / 4] = 6;
		sequence[kSequenceArrayOffset / 4] = Address(items);
		sequence[kSequenceOwnerOffset / 4] = Address(owner);
		sequence[kSequenceStateOffset / 4] = 1;
	}
	Case Run(bool unreadable = false) const {
		ScanResult scan{4, 6, unreadable, false};
		Case c;
		Describe(Address(sequence), scan, c);
		return c;
	}
};

void TestSwapped() {
	std::printf("A swapped interpolator\n");
	World w;
	const Case c = w.Run();
	Check(std::strcmp(c.sequenceName, "SpecialIdle_Cast") == 0 && c.state == 1, "the sequence's name and state");
	Check(c.owner == Address(w.owner) && std::strcmp(c.ownerTargetName, "BASE MagicEffects\\Fireball.NIF") == 0,
	      "its manager and the manager's model");
	Check(c.index == 4 && c.count == 6 && c.blendIndex == 0 && c.interpolator == 0x1E001000, "the item");
	Check(c.blendRead && c.blend == Address(w.deadBlock) && c.blendVtable == 0x72616843, "the dead block read: \"Char\"");
	Check(std::strcmp(c.blendClass, "no class name") == 0, "text has no class");
	Check(c.controllerRead && std::strcmp(c.controllerClass, "NiAlphaController") == 0, "the controller's class");
	Check(c.target == Address(w.flame) && std::strcmp(c.targetName, "Flame") == 0, "the node it drives");
	Check(c.targetUnderOwner == Reach::Yes, "that node is in the manager's model");
	Check(c.controllerInterp == Address(w.otherInterp) && std::strcmp(c.controllerInterpClass, "NiBlendFloatInterpolator") == 0,
	      "the interpolator it holds now");
	Check(c.verdict == Verdict::Swapped, "verdict: swapped");
}

void TestOtherFlows() {
	std::printf("The other flows\n");
	World w;
	w.controller[kControllerInterpolatorOffset / 4] = Address(w.deadBlock);
	Check(w.Run().verdict == Verdict::ControllerHoldsIt, "the controller holds the dead block itself");

	World x;
	x.controller[kControllerTargetOffset / 4] = Address(x.stranger);
	Case c = x.Run();
	Check(c.targetUnderOwner == Reach::No && c.verdict == Verdict::OtherModel, "a node of another model: other model");

	World y;
	y.controller[kControllerTargetOffset / 4] = Address(y.property);
	c = y.Run();
	Check(c.targetUnderOwner == Reach::Unknown && c.verdict == Verdict::Swapped, "a property as the target: place not known");

	World z;
	z.items[(4 * kItemStride + kItemControllerOffset) / 4] = Hole();
	c = z.Run();
	Check(!c.controllerRead && c.verdict == Verdict::NoController, "a controller on a page given back: no story");
	z.items[(4 * kItemStride + kItemControllerOffset) / 4] = 0;
	Check(!z.Run().controllerRead, "no controller at all: no story");

	World u;
	c = u.Run(true);
	Check(!c.blendRead && c.verdict == Verdict::Swapped, "the scan found the block unreadable: not read again");
	u.items[(4 * kItemStride + kItemBlendOffset) / 4] = Hole() + 0x750;
	c = u.Run(false);
	Check(!c.blendRead, "a block on a page given back: not read");

	World o;
	o.sequence[kSequenceOwnerOffset / 4] = 0;
	c = o.Run();
	Check(c.owner == 0 && c.ownerTargetName[0] == '\0' && c.targetUnderOwner == Reach::Unknown,
	      "no owner: no model, the place not known");

	World t;
	t.flame[0] = 0;  // a target whose vtable says nothing
	c = t.Run();
	Check(c.targetUnderOwner == Reach::Unknown, "a target of no known class: not walked");
}

}  // namespace

int main() {
	TestSwapped();
	TestOtherFlows();
	std::printf(g_failures == 0 ? "StaleBlendDescribeTest: all passed\n" : "StaleBlendDescribeTest: %d failed\n", g_failures);
	return g_failures == 0 ? 0 : 1;
}
