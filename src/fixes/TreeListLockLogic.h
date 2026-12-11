#pragma once

// [Fixes] TreeListLock: the list of all tree models is read and changed by one thread at a time.
//
// What the game does (Oblivion 1.2.0.416): SpeedTree keeps every tree model that is not an instance
// in one static vector (0x00B42984: first 0x00B42988, last 0x00B4298C). Three places touch it and
// none of them takes a lock:
// - CSpeedTreeRT::NotifyAllTreesOfEvent 0x0078C4D0 walks it. BSTreeManager::Update 0x0055FA50 calls
//   it every frame on the main thread, through CSpeedTreeRT::SetTime 0x0078D3F0 (the call at
//   0x0078D42D) and CSpeedTreeRT::SetCamera 0x0078D140 (0x0078D286, 0x0078D29C).
// - CSpeedTreeRT's constructor adds the new tree (the push_back at 0x0078D8DD, its only one).
// - CSpeedTreeRT::~CSpeedTreeRT 0x0078C9B0 takes the tree out (0x0078C9C4 - 0x0078CA53) and then
//   frees what the walk reads through the tree.
// The game builds trees on its loading thread (BSTreeManager::CreateTreeForReference 0x0055F800
// makes the model, the model a CSpeedTreeRT). An add that has to grow the vector frees the old
// storage before the vector's pointers name the new one; a walk on the main thread in that moment
// reads freed memory.
//
// Seen: Anvil's harbour without any other plugin of this author (2026-12-11): an access violation
// reading 0x00000010 at 0x0078C56C, the walk's "tree->engine" with a null tree, called from SetTime
// (return 0x0078D432) under BSTreeManager::Update (0x0055FA7D). The vector's first slot read null
// with thirteen slots to go. That an add on the loading thread had just freed that storage is
// derived from the three places above; the other thread was not caught in the act.
//
// Measured with the fix on (2026-12-11, three runs): the loading thread does add trees to the list
// (the harbour, the flight round the Imperial City), and in both flights it came to walk the list
// once while the main thread destroyed a tree, and waited. No crash; the flight's and the harbour's
// frame rates as without the fix (88.9 and 89.9 at 90 Hz).
//
// The fix puts one lock round the three places. The walk holds it for a few microseconds a frame,
// an add for one push_back, a destructor for its whole run, so the walk never reads a tree that is
// being taken apart. Not covered: a tree's own parts replaced by the loading thread while it is
// already in the list (CSpeedTreeRT::LoadTree and Compute).
//
// Plain values only (TreeListLockTest).

#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace ecf::tree_list {

enum class Mode : uint8_t { Off, Fix, Probe };

constexpr Mode ModeOf(int key) {
	return key == 1 ? Mode::Fix : key == 2 ? Mode::Probe : Mode::Off;
}

// CSpeedTreeRT::NotifyAllTreesOfEvent(int): cdecl, static.
constexpr uint32_t kWalk = 0x0078C4D0;
// push ebp / mov ebp,esp / push -1: three whole instructions, nothing relative.
constexpr uint8_t kWalkBytes[] = {0x55, 0x8B, 0xEC, 0x6A, 0xFF};
constexpr uint32_t kWalkDisplaced = sizeof(kWalkBytes);

// CSpeedTreeRT::~CSpeedTreeRT: thiscall, no argument, a plain ret (0x0078CC96).
constexpr uint32_t kDestructor = 0x0078C9B0;
// sub esp,8 / push ebx / push ebp / push esi: four whole instructions, nothing relative.
constexpr uint8_t kDestructorBytes[] = {0x83, 0xEC, 0x08, 0x53, 0x55, 0x56};
constexpr uint32_t kDestructorDisplaced = sizeof(kDestructorBytes);

// The constructor's "call vector::push_back" with ecx = 0x00B42984 and the new tree's address on
// the stack; the callee (0x00791770) is a thiscall that pops one argument.
constexpr uint32_t kAddSite = 0x0078D8DD;
constexpr uint8_t kAddSiteBytes[] = {0xE8, 0x8E, 0x3E, 0x00, 0x00};
constexpr uint32_t kPushBack = 0x00791770;

enum class What : uint8_t { Walk, Add, Destroy };

constexpr const char* WhatName(What what) {
	return what == What::Walk ? "walk the tree list" : what == What::Add ? "add a tree to the list" : "destroy a tree";
}

// One meeting of two threads at the list.
struct Case {
	uint32_t number = 0;
	uint32_t thread = 0;       // the one that came second
	uint32_t otherThread = 0;  // the one that was at the list
	What what = What::Walk;
	What otherWhat = What::Walk;
	bool mainThread = false;   // the second one is the game's main thread
	Mode mode = Mode::Fix;
};

// The log line of a case. Returns its length, 0 when it did not fit.
inline int FormatCase(char* out, size_t capacity, const Case& c) {
	const int n = std::snprintf(out, capacity,
	                            "TreeListLock: case %u - thread %u (%s) came to %s while thread %u was at work on it (to %s); %s",
	                            c.number, c.thread, c.mainThread ? "the main thread" : "not the main thread",
	                            WhatName(c.what), c.otherThread, WhatName(c.otherWhat),
	                            c.mode == Mode::Fix ? "it waited its turn" : "left as it is (probe)");
	return n > 0 && static_cast<size_t>(n) < capacity ? n : 0;
}

}  // namespace ecf::tree_list
