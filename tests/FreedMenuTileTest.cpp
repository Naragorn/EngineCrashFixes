// The tile under the cursor and the two stubs that drop it (src/fixes/FreedMenuTileLogic.h). The stubs run
// here: 32-bit code, called with the registers and the stack as InterfaceManager::Idle has them.

#include <cstdio>
#include <cstring>

#ifndef _WIN32
#include <sys/mman.h>
#endif

#include "fixes/FreedMenuTileLogic.h"

namespace {

using namespace ecf::menu_tile;

int g_failures = 0;
int g_gone = 0;

void Check(bool condition, const char* what) {
	std::printf("  %s  %s\n", condition ? "ok  " : "FAIL", what);
	g_failures += condition ? 0 : 1;
}

extern "C" int Gone() { return g_gone; }

#ifndef _WIN32
// Idle's frame in small: ebx the tile, [esp+30h] its menu, edi 0, esi the manager.
struct Taken {
	uint32_t tile;
	uint32_t menu;
	uint32_t eax;
	bool zero;
};

Taken CallTakeUp(const void* stub, uint32_t tile, uint32_t menu) {
	Taken out{};
	uint8_t zero = 0;
	uint32_t ebxOut = tile;
	uint32_t menuOut = menu;
	uint32_t eaxOut = reinterpret_cast<uint32_t>(stub);
	__asm__ volatile(
		"pushl %%edi\n\t"
		"subl $0x34, %%esp\n\t"
		"movl %%ecx, 0x30(%%esp)\n\t"
		"xorl %%edi, %%edi\n\t"
		"call *%%eax\n\t"
		"sete %%dl\n\t"
		"movl 0x30(%%esp), %%ecx\n\t"
		"leal 0x34(%%esp), %%esp\n\t"
		"popl %%edi\n\t"
		: "+a"(eaxOut), "+b"(ebxOut), "+c"(menuOut), "=d"(zero)
		:
		: "memory", "cc");
	out.tile = ebxOut;
	out.menu = menuOut;
	out.eax = eaxOut;
	out.zero = zero != 0;
	return out;
}

bool CallAfterClick(const void* stub, const uint8_t* manager) {
	uint8_t zero = 0;
	uint32_t target = reinterpret_cast<uint32_t>(stub);
	__asm__ volatile("call *%%eax\n\t sete %%dl\n\t" : "+a"(target), "=d"(zero) : "S"(manager) : "ecx", "memory", "cc");
	return zero != 0;
}

void RunStubs() {
	auto* code = static_cast<uint8_t*>(
		mmap(nullptr, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0));
	const auto at = reinterpret_cast<uint32_t>(code);
	const auto gone = reinterpret_cast<uint32_t>(&Gone);
	Check(BuildAfterClick(code, kStubCapacity, at, gone) != 0, "the stub after the click fits");
	Check(BuildTakeUp(code + kStubCapacity, kStubCapacity, at + kStubCapacity, gone) != 0, "the take-up stub fits");
	uint8_t manager[0x100] = {};
	uint32_t clicked = 0x1234;
	std::memcpy(manager + 0x98, &clicked, 4);
	g_gone = 0;
	Check(!CallAfterClick(code, manager), "nothing deleted: the copy stays");
	g_gone = 1;
	Check(CallAfterClick(code, manager), "the tile deleted: the copy is cleared though the clicked one stands");
	clicked = 0;
	std::memcpy(manager + 0x98, &clicked, 4);
	g_gone = 0;
	Check(CallAfterClick(code, manager), "the clicked one deleted: cleared, as the game does");

	Taken t = CallTakeUp(code + kStubCapacity, 0x500, 0x600);
	Check(t.tile == 0x500 && t.menu == 0x600 && t.eax == 0x600 && !t.zero, "taken up unchanged");
	t = CallTakeUp(code + kStubCapacity, 0x500, 0);
	Check(t.tile == 0x500 && t.eax == 0 && t.zero, "no menu: the game's own answer");
	g_gone = 1;
	t = CallTakeUp(code + kStubCapacity, 0x500, 0x600);
	Check(t.tile == 0 && t.menu == 0 && t.eax == 0 && t.zero, "the tile deleted: tile and menu are none");
}
#endif

}  // namespace

int main() {
	Picked picked;
	picked.Found(0x10);
	picked.Released(0x20);
	Check(!picked.Gone(), "another tile's end does not matter");
	picked.Released(0x10);
	Check(picked.Gone() && picked.Tell() && !picked.Tell(), "its own does, and is told once");
	picked.Found(0);
	picked.Released(0);
	Check(!picked.Gone() && !picked.Tell(), "nothing under the cursor is never lost");
#ifndef _WIN32
	RunStubs();
#endif
	std::printf("%s\n", g_failures == 0 ? "PASS" : "FAIL");
	return g_failures == 0 ? 0 : 1;
}
