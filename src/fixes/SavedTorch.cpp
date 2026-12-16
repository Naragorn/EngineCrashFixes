#include "fixes/SavedTorch.h"

#include <windows.h>

#include "CallSite.h"
#include "CodeWriter.h"
#include "Memory.h"
#include "Types.h"
#include "fixes/CaseLog.h"
#include "fixes/SavedTorchLogic.h"

namespace ecf::saved_torch {
namespace {

using HangFn = void(__fastcall*)(UInt32 process, UInt32 edx, UInt32 drawn, UInt32 biped, UInt32 animation, UInt32 actor);
using NodeFn = UInt32(__fastcall*)(UInt32 process, UInt32 edx, UInt32 biped);
using AttachFn = void(__fastcall*)(UInt32 node, UInt32 edx, UInt32 child, UInt32 firstAvailable);
using DetachFn = UInt32(__fastcall*)(UInt32 node, UInt32 edx, UInt32* out, UInt32 child);
using DropFn = void(__fastcall*)(UInt32* pointer, UInt32 edx);

constexpr UInt32 kDropPointer = 0x007016A0;  // NiPointer's destructor: lets go of what it holds
constexpr UInt32 kFormIdOffset = 0x0C;
constexpr UInt32 kParentOffset = 0x1C;  // NiAVObject: mov ebx,[edi+1Ch] at 0x0047C408

Mode g_mode = Mode::Off;
CaseLog g_cases;

UInt32 Read32(UInt32 address) { return *reinterpret_cast<const UInt32*>(address); }

void Attach(UInt32 node, UInt32 child) {
	reinterpret_cast<AttachFn>(Read32(Read32(node) + kAttachChildSlot))(node, 0, child, 1);
}

// The child off the node; *held keeps it alive until Drop.
void Detach(UInt32 node, UInt32 child, UInt32* held) {
	reinterpret_cast<DetachFn>(Read32(Read32(node) + kDetachChildSlot))(node, 0, held, child);
}

void Drop(UInt32* held) { reinterpret_cast<DropFn>(kDropPointer)(held, 0); }

// The node whose torch the game is about to take for the bow; 0 when this is not the case.
UInt32 TorchNode(UInt32 process, UInt32 drawn, UInt32 biped) {
	const UInt32 torch = Read32(kSavedTorchClone);
	if ((drawn & 0xFF) != 0 || torch == 0 || biped == 0 || Read32(biped + kTorchSlotClone) != 0 ||
	    Read32(process + kProcessWeapon) == 0 || *reinterpret_cast<const UInt8*>(process + kProcessBow) == 0) {
		return 0;
	}
	const UInt32 node = reinterpret_cast<NodeFn>(Read32(Read32(process) + kProcessTorchNodeSlot))(process, 0, biped);
	if (node == 0 || !TorchInFirstPlace(reinterpret_cast<const uint32_t*>(Read32(node + kChildren)),
	                                    *reinterpret_cast<const UInt16*>(node + kChildrenSize), torch)) {
		return 0;
	}
	return node;
}

// In place of the call: ecx the process, edx the function the game would have called.
void __fastcall OnHang(UInt32 process, UInt32 function, UInt32 drawn, UInt32 biped, UInt32 animation, UInt32 actor) {
	const auto hang = reinterpret_cast<HangFn>(function);
	const UInt32 node = TorchNode(process, drawn, biped);
	if (node == 0) {
		hang(process, 0, drawn, biped, animation, actor);
		return;
	}
	const UInt32 torch = Read32(kSavedTorchClone);
	if (g_mode == Mode::Fix) {
		UInt32 held = 0;
		Detach(node, torch, &held);
		hang(process, 0, drawn, biped, animation, actor);
		Attach(node, torch);
		Drop(&held);
	} else {
		hang(process, 0, drawn, biped, animation, actor);
	}
	if (g_cases.Take()) {
		g_cases.Line()("SavedTorch (%s): case %u - actor %08X sheathed a bow while its things were rebuilt, its torch "
		               "in the hand; now the torch is %s",
		               g_mode == Mode::Fix ? "fixed" : "probe", g_cases.Cases(), Read32(actor + kFormIdOffset),
		               Read32(torch + kParentOffset) == node ? "still there"
		                                                     : "on the back, and the bow's removal will delete it");
	}
}

// push eax / [mov edx,[edi]] / call OnHang / jmp back. OnHang pops the four arguments, as the game's does.
bool BuildStub(UInt8* code, UInt32 capacity, UInt32 address, bool functionInVtable) {
	CodeWriter writer(code, capacity, address);
	writer.PushEax();
	if (functionInVtable) {
		writer.Byte(0x8B);
		writer.Byte(0x17);
	}
	writer.CallRelative(reinterpret_cast<UInt32>(&OnHang));
	writer.JumpRelative(kBack);
	return !writer.Overflowed();
}

bool Patch() {
	constexpr UInt32 kCapacity = 16;
	auto* code = static_cast<UInt8*>(AllocExecutable(2 * kCapacity));
	if (code == nullptr) {
		return false;
	}
	const UInt32 at = reinterpret_cast<UInt32>(code);
	if (!BuildStub(code, kCapacity, at, false) || !BuildStub(code + kCapacity, kCapacity, at + kCapacity, true)) {
		return false;
	}
	UInt8 first[5];
	UInt8 second[5];
	BuildRelative(first, kJumpOpcode, kFirstSite, at);
	BuildRelative(second, kJumpOpcode, kSecondSite, at + kCapacity);
	return SafeWrite(kFirstSite, first, sizeof(first)) && SafeWrite(kSecondSite, second, sizeof(second));
}

}  // namespace

bool Install(int mode, uint32_t linesPerMinute, LogFn log) {
	static bool s_done = false;
	static bool s_installed = false;
	if (s_done) {
		return s_installed;
	}
	s_done = true;
	g_mode = ModeOf(mode);
	g_cases.Open("SavedTorch", linesPerMinute, log);
	if (g_mode == Mode::Off) {
		log("SavedTorch: off - the game's own code runs");
		return false;
	}
	if (!Verify(kFirstSite, kFirstBytes, sizeof(kFirstBytes)) ||
	    !Verify(kSecondSite, kSecondBytes, sizeof(kSecondBytes))) {
		char first[32];
		char second[32];
		DescribeBytes(kFirstSite, first, sizeof(first));
		DescribeBytes(kSecondSite, second, sizeof(second));
		log("SavedTorch: refused - %08X reads %s and %08X reads %s, not the game's own bytes (another plugin's patch, "
		    "or another game version); the game's own code runs",
		    kFirstSite, first, kSecondSite, second);
		return false;
	}
	s_installed = Patch();
	log(s_installed ? "SavedTorch: installed (%s) at %08X and %08X - a torch in the hand is %s"
	                : "SavedTorch: refused - could not write the patches",
	    g_mode == Mode::Fix ? "fixed" : "probe", kFirstSite, kSecondSite,
	    g_mode == Mode::Fix ? "not taken for the bow when an actor's things are rebuilt"
	                        : "logged when the game takes it for the bow");
	return s_installed;
}

}  // namespace ecf::saved_torch
