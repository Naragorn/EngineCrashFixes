#pragma once

#include <cstdint>

// [Fixes] FreedMenuTile: a menu element deleted by a click is not used again in the same frame
// (FreedMenuTileLogic.h). Four patches in InterfaceManager::Idle 0x005821F0 and an entry detour on
// Tile::Release 0x0058DA70 (Oblivion 1.2.0.416).

namespace ecf {

using LogFn = void (*)(const char* format, ...);

namespace menu_tile {

// Mode 1: fixed. 2: the probe - each case logged, the game goes on with the deleted tile.
bool Install(int mode, uint32_t linesPerMinute, LogFn log);

}  // namespace menu_tile
}  // namespace ecf
