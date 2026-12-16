// When the game would take the waiting torch for the bow (src/fixes/SavedTorchLogic.h).

#include <cstdio>

#include "fixes/SavedTorchLogic.h"

namespace {

using namespace ecf::saved_torch;

int g_failures = 0;

void Check(bool condition, const char* what) {
	std::printf("  %s  %s\n", condition ? "ok  " : "FAIL", what);
	g_failures += condition ? 0 : 1;
}

}  // namespace

int main() {
	constexpr uint32_t kTorch = 0x100;
	constexpr uint32_t kBow = 0x200;
	const uint32_t torchFirst[] = {kTorch, kBow};
	const uint32_t torchLater[] = {0, kTorch};
	const uint32_t bowOnly[] = {kBow, 0};
	Check(TorchInFirstPlace(torchFirst, 2, kTorch), "the torch in the first place is the one the game would take");
	Check(!TorchInFirstPlace(torchLater, 2, kTorch), "not one behind an empty place: the game looks at the first only");
	Check(!TorchInFirstPlace(bowOnly, 2, kTorch), "a torch left in the buffer by another actor is not on this node");
	Check(!TorchInFirstPlace(nullptr, 0, kTorch) && !TorchInFirstPlace(torchLater, 2, 0), "no children, or no torch waiting");
	Check(kFirstSite + sizeof(kFirstBytes) == 0x0047C29A, "the first patch ends where the other branch begins");
	Check(kSecondSite + sizeof(kSecondBytes) == kBack, "the second ends where both go on");
	std::printf("%s\n", g_failures == 0 ? "PASS" : "FAIL");
	return g_failures == 0 ? 0 : 1;
}
