#include "fixes/FreedMenuTile.h"

#include <windows.h>

#include <cstring>

#include "CallSite.h"
#include "EntryDetour.h"
#include "Memory.h"
#include "Types.h"
#include "fixes/CaseLog.h"
#include "fixes/FreedMenuTileLogic.h"

namespace ecf::menu_tile {
namespace {

using SearchFn = UInt32(__fastcall*)(UInt32 manager, UInt32 edx, UInt32 argument);
using ReleaseFn = void(__fastcall*)(UInt32 tile, UInt32 edx);

Mode g_mode = Mode::Off;
CaseLog g_cases;
Picked g_picked;  // menus run on the main thread only
ReleaseFn g_release = nullptr;

UInt32 __fastcall OnSearch(UInt32 manager, UInt32 /*edx*/, UInt32 argument) {
	const UInt32 tile = reinterpret_cast<SearchFn>(kSearch)(manager, 0, argument);
	g_picked.Found(tile);
	return tile;
}

void __fastcall OnRelease(UInt32 tile, UInt32 /*edx*/) {
	g_picked.Released(tile);
	g_release(tile, 0);
}

int __cdecl Gone() {
	if (g_picked.Tell() && g_cases.Take()) {
		g_cases.Line()("FreedMenuTile (%s): case %u - the menu element at %08X, under the cursor, was deleted while "
		               "the menus were told about the mouse; %s",
		               g_mode == Mode::Fix ? "fixed" : "probe", g_cases.Cases(), g_picked.Tile(),
		               g_mode == Mode::Fix ? "not used again" : "the game goes on with it");
	}
	return g_mode == Mode::Fix && g_picked.Gone() ? 1 : 0;
}

struct Site {
	UInt32 address;
	const UInt8* bytes;
	UInt32 length;
};

constexpr Site kSites[] = {
	{kSearchSite, kSearchBytes, sizeof(kSearchBytes)},
	{kRelease, kReleaseBytes, sizeof(kReleaseBytes)},
	{kAfterClick, kAfterClickBytes, sizeof(kAfterClickBytes)},
	{kTakeUp[0], kTakeUpBytes, sizeof(kTakeUpBytes)},
	{kTakeUp[1], kTakeUpBytes, sizeof(kTakeUpBytes)},
};

// The instructions at the site replaced by a call or jump to target and nops for the rest.
bool Replace(const Site& site, UInt8 opcode, UInt32 target) {
	UInt8 patch[8];
	std::memset(patch, 0x90, sizeof(patch));
	BuildRelative(patch, opcode, site.address, target);
	return SafeWrite(site.address, patch, site.length);
}

bool Patch() {
	auto* code = static_cast<UInt8*>(AllocExecutable(3 * kStubCapacity));
	if (code == nullptr) {
		return false;
	}
	const UInt32 at = reinterpret_cast<UInt32>(code);
	const UInt32 gone = reinterpret_cast<UInt32>(&Gone);
	const UInt32 takeUp = at + kStubCapacity;
	const UInt32 trampoline = at + 2 * kStubCapacity;
	if (BuildAfterClick(code, kStubCapacity, at, gone) == 0 ||
	    BuildTakeUp(code + kStubCapacity, kStubCapacity, takeUp, gone) == 0 ||
	    BuildEntryTrampoline(code + 2 * kStubCapacity, kStubCapacity, trampoline, kRelease, kReleaseBytes,
	                         sizeof(kReleaseBytes)) == 0) {
		return false;
	}
	g_release = reinterpret_cast<ReleaseFn>(trampoline);
	// The readers first: until the search's call is redirected no tile is noted and none is ever gone.
	return Replace(kSites[2], kCallOpcode, at) && Replace(kSites[3], kCallOpcode, takeUp) &&
	       Replace(kSites[4], kCallOpcode, takeUp) &&
	       Replace(kSites[1], kJumpOpcode, reinterpret_cast<UInt32>(&OnRelease)) &&
	       Replace(kSites[0], kCallOpcode, reinterpret_cast<UInt32>(&OnSearch));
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
	g_cases.Open("FreedMenuTile", linesPerMinute, log);
	if (g_mode == Mode::Off) {
		log("FreedMenuTile: off - the game's own code runs");
		return false;
	}
	for (const Site& site : kSites) {
		if (!Verify(site.address, site.bytes, site.length)) {
			char bytes[32];
			DescribeBytes(site.address, bytes, sizeof(bytes));
			log("FreedMenuTile: refused - %08X reads %s, not the game's own bytes (another plugin's patch, or "
			    "another game version); the game's own code runs",
			    site.address, bytes);
			return false;
		}
	}
	s_installed = Patch();
	log(s_installed ? "FreedMenuTile: installed (%s) at %08X and %08X - a menu element deleted by a click is %s"
	                : "FreedMenuTile: refused - could not write the patches",
	    g_mode == Mode::Fix ? "fixed" : "probe", kSearchSite, kRelease,
	    g_mode == Mode::Fix ? "not used again in the same frame" : "logged and the game left as it is");
	return s_installed;
}

}  // namespace ecf::menu_tile
