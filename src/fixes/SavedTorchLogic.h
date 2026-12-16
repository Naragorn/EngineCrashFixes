#pragma once

// [Fixes] SavedTorch: a burning torch is not hung on the back, and then deleted, with a bow.
//
// What the game does (Oblivion 1.2.0.416): BipedAnim::LoadBipedParts 0x0047BC40 rebuilds what an actor
// wears, slot by slot. What was there before waits in one shared buffer (0x00B33C80, 16 slots of 16
// bytes); a slot that stays the same is taken back when the loop comes to it. The weapon is slot 9, the
// torch slot 14. After a new weapon the loop has the process hang it on the hand or the sheath
// (0x00656270, called at 0x0047C296 and 0x0047C2C1). A bow's hand is the node that also holds a torch.
// Sheathing, that function takes the node's first child, unless it is the torch - and asks the actor's
// slot 14 for the torch (0x00478180), which is still empty: the torch waits in the buffer. So the torch is
// taken for the bow and hung on the back. The bow's removal later throws away everything on the back
// (BipedAnim::RemovePart 0x00478780), the torch with it, while slot 14, filled again by then, still points
// at it. The next thing that touches that slot - the actor going through a door - works with freed
// memory. Found by the viblivion project (EchoEclipseWolf, behind a crash at the Bruma gate); read here in
// the game's code and measured 2026-12-15 (tests/harness/saved-torch.txt): the torch on the back, and a
// crash at 0x004DE2D1 (TESObjectREFR::RemoveFlames, from 0x004787AB in RemovePart, from ~BipedAnim).
// Engine Bug Fixes (Nexus) mends the same fault inside 0x00656270 (its BowAndTorch3DFix); with it this one
// meets no case.
//
// The fix takes the waiting torch out of the hand for the time of that one call and puts it back. Plain values only (SavedTorchTest).

#include <cstdint>

namespace ecf::saved_torch {

enum class Mode : uint8_t { Off, Fix, Probe };

constexpr Mode ModeOf(int key) {
	return key == 1 ? Mode::Fix : key == 2 ? Mode::Probe : Mode::Off;
}

// The two calls, with the push before them so that a jump fits. Both go on at kBack. At the first the
// function is in edx, at the second edi points at its slot in the vtable.
constexpr uint32_t kFirstSite = 0x0047C295;
constexpr uint8_t kFirstBytes[] = {0x50, 0xFF, 0xD2, 0xEB, 0x29};  // push eax / call edx / jmp kBack
constexpr uint32_t kSecondSite = 0x0047C2BE;
constexpr uint8_t kSecondBytes[] = {0x50, 0x8B, 0x07, 0xFF, 0xD0};  // push eax / mov eax,[edi] / call eax
constexpr uint32_t kBack = 0x0047C2C3;

constexpr uint32_t kTorchSlotClone = 0x134;          // BipedAnim, slot 14: mov eax,[ecx+134h] at 0x00478190
constexpr uint32_t kSavedTorchClone = 0x00B33D68;    // the buffer's: 0x00B33C80 + 14 * 16 + 8
constexpr uint32_t kProcessWeapon = 0xE4;            // cmp [ebp+E4h],0 at 0x0065627E
constexpr uint32_t kProcessBow = 0xF4;               // byte, at 0x006562AD
constexpr uint32_t kProcessTorchNodeSlot = 0x11C;    // thiscall(biped), at 0x006562BF

// NiNode: its children's array and the two methods.
constexpr uint32_t kChildren = 0xB0;       // mov ecx,[ecx+B0h] at 0x004057A4
constexpr uint32_t kChildrenSize = 0xB6;   // movzx edx,word [ecx+B6h] at 0x00405790
constexpr uint32_t kAttachChildSlot = 0x84;  // thiscall(child, firstAvailable)
constexpr uint32_t kDetachChildSlot = 0x88;  // thiscall(NiPointer* out, child)

// Whether the game would take the torch for the bow: it looks at the node's first place only.
// children: the node's places (null ones between them), torch: the buffer's torch.
inline bool TorchInFirstPlace(const uint32_t* children, uint32_t size, uint32_t torch) {
	return torch != 0 && size != 0 && children[0] == torch;
}

}  // namespace ecf::saved_torch
