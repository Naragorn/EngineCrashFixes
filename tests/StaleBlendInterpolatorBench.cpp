// Not a test: times the StaleBlendInterpolator probe's common path - ScanGuarded over a sequence whose
// blend interpolators are all alive, as the detour runs it before every SetInterpsWeightAndTime - on
// this machine, in this (32-bit) build. Each blend interpolator in a block of its own, as the pools
// hand them out; one sequence's memory, warm in the cache as it is in the game's frame.

#include <windows.h>

#include <cstdio>
#include <vector>

#include "fixes/GuardedRead.h"
#include "fixes/StaleBlendInterpolatorLogic.h"

namespace {

using namespace ecf::stale_blend;

double NsPerCall(UInt32 items, UInt32 calls, bool mixed) {
	std::vector<UInt32> sequence(0x70 / 4, 0);
	std::vector<UInt32> array(items * kItemStride / 4, 0);
	std::vector<UInt32> blocks(items * 0x34 / 4 + 1, 0);
	for (UInt32 i = 0; i < items; ++i) {
		UInt32* block = &blocks[i * 0x34 / 4];
		*block = kBlendVtables[mixed ? i % 7 : 0];
		array[(i * kItemStride + kItemBlendOffset) / 4] = reinterpret_cast<UInt32>(block);
	}
	sequence[kSequenceCountOffset / 4] = items;
	sequence[kSequenceArrayOffset / 4] = reinterpret_cast<UInt32>(array.data());
	const UInt32 address = reinterpret_cast<UInt32>(sequence.data());
	LARGE_INTEGER f, a, b;
	QueryPerformanceFrequency(&f);
	volatile UInt32 sink = 0;
	QueryPerformanceCounter(&a);
	for (UInt32 c = 0; c < calls; ++c) {
		sink = sink + ScanGuarded(address, 0).index;
	}
	QueryPerformanceCounter(&b);
	return static_cast<double>(b.QuadPart - a.QuadPart) * 1e9 / static_cast<double>(f.QuadPart) / calls;
}

}  // namespace

int main() {
	const UInt32 sizes[] = {0, 5, 20, 80};
	std::printf("StaleBlendInterpolator probe, common path (ScanGuarded, all alive), 32-bit:\n");
	for (int mixed = 0; mixed < 2; ++mixed) {
		std::printf(mixed != 0 ? " the seven classes in turn (the compare's worst mix):\n"
		                       : " every item a NiBlendTransformInterpolator (a character's KF sequence):\n");
		for (UInt32 items : sizes) {
			double best = 1e30;
			for (int run = 0; run < 5; ++run) {
				const double ns = NsPerCall(items, 2000000, mixed != 0);
				best = ns < best ? ns : best;
			}
			std::printf("  %3u items: %.1f ns a call (best of 5 runs of 2,000,000 calls)\n", items, best);
		}
	}
	return 0;
}
