#pragma once

// [Fixes] FreedMenuTile: a menu element that a click deleted is no longer taken for the one under the
// cursor.
//
// What the game does (Oblivion 1.2.0.416), InterfaceManager::Idle 0x005821F0, once a frame in menus: it
// looks for the tile under the cursor (0x00582406, the tile in ebx and [esp+2Ch], its menu in
// [esp+30h]) and then tells the menus what happened: leave (0x00582471), drag leave (0x005824D0), drag
// enter (0x00582517), click (0x0058262E), leave (0x005826B1). Each of these runs a menu's own code,
// which may delete tiles. A tile that goes (Tile::Release 0x0058DA70) clears the manager's pointers to
// itself, but not Idle's own. After the click Idle only asks whether the clicked tile is still there
// (0x00582630). When the click deleted another one, the one under the cursor now - a dialogue's "Continue"
// that makes a new list of topics - Idle goes on with it: it writes the highlight into freed memory and
// keeps it as the tile under the cursor. (read; found by the viblivion project, whose 64-bit game crashes
// there. Here the memory is usually still the game's, so it mostly goes unnoticed. Measured 2026-12-15: a
// case when an item is dropped in the inventory.)
//
// The fix notes the tile the search found and watches Tile::Release for it. Where Idle goes on with its
// own copy, it is told "no tile" instead. Byte generation only (FreedMenuTileTest).

#include <cstdint>

#include "CodeWriter.h"

namespace ecf::menu_tile {

enum class Mode : uint8_t { Off, Fix, Probe };

constexpr Mode ModeOf(int key) {
	return key == 1 ? Mode::Fix : key == 2 ? Mode::Probe : Mode::Off;
}

// The search's call in Idle: thiscall on the manager with one dword.
constexpr uint32_t kSearchSite = 0x00582406;
constexpr uint8_t kSearchBytes[] = {0xE8, 0x85, 0xEF, 0xFF, 0xFF};
constexpr uint32_t kSearch = 0x00581390;

// Tile::Release: push ecx / push ebx / push ebp / mov ebp,ecx.
constexpr uint32_t kRelease = 0x0058DA70;
constexpr uint8_t kReleaseBytes[] = {0x51, 0x53, 0x55, 0x8B, 0xE9};

// After the click: cmp dword [esi+98h],0; the jne behind it skips "no tile".
constexpr uint32_t kAfterClick = 0x00582630;
constexpr uint8_t kAfterClickBytes[] = {0x83, 0xBE, 0x98, 0x00, 0x00, 0x00, 0x00};

// Where Idle takes its copy up again, before the drag enter and before the new highlight:
// mov eax,[esp+30h] / cmp eax,edi (edi is 0 there); the je behind it is "no menu".
constexpr uint32_t kTakeUp[] = {0x005824D4, 0x005826B5};
constexpr uint8_t kTakeUpBytes[] = {0x8B, 0x44, 0x24, 0x30, 0x3B, 0xC7};

constexpr uint32_t kStubCapacity = 32;

// Called in place of kAfterClick's compare. gone: cdecl, nonzero when the tile was deleted and is to be
// dropped. Answers with the zero flag set for "no tile" - the game's own branch then clears its copy.
// eax, ecx and edx are free there: the click's call is right before, and the next reads are writes.
inline uint32_t BuildAfterClick(uint8_t* buffer, uint32_t capacity, uint32_t address, uint32_t gone) {
	CodeWriter code(buffer, capacity, address);
	code.CallRelative(gone);
	const uint8_t tail[] = {
		0x85, 0xC0,                                // test eax,eax
		0x75, 0x08,                                // jne drop
		0x83, 0xBE, 0x98, 0x00, 0x00, 0x00, 0x00,  // cmp dword [esi+98h],0
		0xC3,                                      // ret
		0x31, 0xC0,                                // drop: xor eax,eax (the zero flag set)
		0xC3,                                      // ret
	};
	code.Bytes(tail, sizeof(tail));
	return code.Overflowed() ? 0 : code.Size();
}

// Called in place of kTakeUp's two instructions: clears Idle's copy (ebx and [esp+30h], four further
// down here for the return address) when the tile was deleted, then does what stood there.
inline uint32_t BuildTakeUp(uint8_t* buffer, uint32_t capacity, uint32_t address, uint32_t gone) {
	CodeWriter code(buffer, capacity, address);
	code.CallRelative(gone);
	const uint8_t tail[] = {
		0x85, 0xC0,              // test eax,eax
		0x74, 0x06,              // je keep
		0x31, 0xDB,              // xor ebx,ebx
		0x89, 0x5C, 0x24, 0x34,  // mov [esp+34h],ebx
		0x8B, 0x44, 0x24, 0x34,  // keep: mov eax,[esp+34h]
		0x3B, 0xC7,              // cmp eax,edi
		0xC3,                    // ret
	};
	code.Bytes(tail, sizeof(tail));
	return code.Overflowed() ? 0 : code.Size();
}

// The tile the search found in this run of Idle, and whether it was deleted since.
class Picked {
public:
	void Found(uint32_t tile) {
		m_tile = tile;
		m_gone = false;
		m_told = false;
	}
	void Released(uint32_t tile) {
		if (tile != 0 && tile == m_tile) {
			m_gone = true;
		}
	}
	bool Gone() const { return m_gone; }
	// True once for each tile found and lost.
	bool Tell() {
		const bool first = m_gone && !m_told;
		m_told = m_told || m_gone;
		return first;
	}
	uint32_t Tile() const { return m_tile; }

private:
	uint32_t m_tile = 0;
	bool m_gone = false;
	bool m_told = false;
};

}  // namespace ecf::menu_tile
