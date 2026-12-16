#include "fixes/DeletionQueue.h"

#include <windows.h>

#include <initializer_list>

#include "CallSite.h"
#include "Memory.h"
#include "Types.h"
#include "fixes/DeletionQueueLogic.h"

namespace ecf::deletion_queue {
namespace {

using FrameFn = void(__fastcall*)(UInt32 self, UInt32 edx);
using VoidFn = void(__cdecl*)();
using DeleteFn = void(__fastcall*)(UInt32 object, UInt32 edx, UInt32 free);

constexpr UInt32 kRefCountOffset = 0x04;
constexpr ULONGLONG kLineEveryMs = 60000;

Mode g_mode = Mode::Off;
LogFn g_log = nullptr;
bool g_lines = false;
LONGLONG g_ticksAllowed = 0;
LONGLONG g_ticksPerSecond = 1;
ULONGLONG g_nextLine = 0;

// Since the start: entries taken, models that were deleted with it, the longest frame's work, the
// longest the queue was.
UInt32 g_taken = 0;
UInt32 g_deleted = 0;
UInt32 g_longest = 0;
LONGLONG g_worstTicks = 0;

Array& Queue() { return *reinterpret_cast<Array*>(kArray); }
CRITICAL_SECTION* Lock() { return reinterpret_cast<CRITICAL_SECTION*>(kLock); }

LONGLONG Now() {
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	return now.QuadPart;
}

// Lets go of the queue's reference, outside the lock; true when it was the last one.
bool Release(UInt32 object) {
	if (InterlockedDecrement(reinterpret_cast<volatile LONG*>(object + kRefCountOffset)) != 0) {
		return false;
	}
	reinterpret_cast<DeleteFn>(**reinterpret_cast<UInt32**>(object))(object, 0, 1);
	return true;
}

void Drain() {
	const LONGLONG begin = Now();
	for (UInt32 n = 0; GoesOn(n, Now() - begin, g_ticksAllowed); ++n) {
		EnterCriticalSection(Lock());
		Array& queue = Queue();
		const UInt32 object = TakeLast(queue, reinterpret_cast<uint32_t*>(queue.entries));
		LeaveCriticalSection(Lock());
		if (object == 0) {
			break;
		}
		++g_taken;
		g_deleted += Release(object) ? 1 : 0;
	}
	const LONGLONG spent = Now() - begin;
	g_worstTicks = spent > g_worstTicks ? spent : g_worstTicks;
}

// How many of the queue's entries only the queue still holds: models the game is done with.
UInt32 HeldByQueueAlone() {
	UInt32 alone = 0;
	EnterCriticalSection(Lock());
	const Array& queue = Queue();
	const auto* slots = reinterpret_cast<const UInt32*>(queue.entries);
	for (UInt32 i = 0; i < queue.size; ++i) {
		alone += slots[i] != 0 && *reinterpret_cast<const UInt32*>(slots[i] + kRefCountOffset) == 1 ? 1 : 0;
	}
	LeaveCriticalSection(Lock());
	return alone;
}

void WriteLine() {
	if (g_mode == Mode::Fix) {
		g_log("DeletionQueue (fixed): %u model(s) let go since the start, %u of them deleted by it; the queue "
		      "was never longer than %u; the longest frame's work %.2f ms",
		      g_taken, g_deleted, g_longest, 1000.0 * static_cast<double>(g_worstTicks) / static_cast<double>(g_ticksPerSecond));
	} else {
		g_log("DeletionQueue (probe): the queue holds %u model(s), %u of them held by nothing else", Queue().size,
		      HeldByQueueAlone());
	}
}

void __fastcall OnFrame(UInt32 self, UInt32 /*edx*/) {
	const UInt32 length = Queue().size;  // a racy read is good enough to see an empty queue
	if (length != 0) {
		g_longest = length > g_longest ? length : g_longest;
		if (g_mode == Mode::Fix) {
			Drain();
		}
	}
	if (g_lines) {
		const ULONGLONG now = GetTickCount64();
		if (now >= g_nextLine) {
			if (g_nextLine != 0) {
				WriteLine();
			}
			g_nextLine = now + kLineEveryMs;
		}
	}
	reinterpret_cast<FrameFn>(kFrameTarget)(self, 0);
}

void __cdecl OnQuit() {
	const UInt32 length = Queue().size;
	g_log("DeletionQueue (%s): at the shutdown of the physics the queue holds %u model(s)%s",
	      g_mode == Mode::Fix ? "fixed" : "probe", length,
	      length == 0 ? "" : g_mode == Mode::Fix ? ", deleted before it" : ", left for the process's end");
	if (g_mode == Mode::Fix && length != 0) {
		reinterpret_cast<VoidFn>(kClearAll)();
	}
	reinterpret_cast<VoidFn>(kQuitTarget)();
}

bool Redirect(UInt32 site, const UInt8 (&bytes)[5], UInt32 to) {
	UInt8 patch[5];
	BuildRelative(patch, bytes[0], site, to);
	return SafeWrite(site, patch, sizeof(patch));
}

}  // namespace

bool Install(int mode, uint32_t linesPerMinute, LogFn log) {
	static bool s_done = false;
	static bool s_installed = false;
	if (s_done) {
		return s_installed;
	}
	s_done = true;
	g_log = log;
	g_mode = ModeOf(mode);
	g_lines = linesPerMinute != 0;
	if (g_mode == Mode::Off) {
		log("DeletionQueue: off - the game's own code runs");
		return false;
	}
	for (const UInt32 site : {kFrameSite, kQuitSite}) {
		if (!Verify(site, site == kFrameSite ? kFrameBytes : kQuitBytes, 5)) {
			char bytes[32];
			DescribeBytes(site, bytes, sizeof(bytes));
			log("DeletionQueue: refused - the call at %08X reads %s, not the game's own bytes (another plugin's "
			    "patch, or another game version); the game's own code runs",
			    site, bytes);
			return false;
		}
	}
	LARGE_INTEGER frequency;
	QueryPerformanceFrequency(&frequency);
	g_ticksPerSecond = frequency.QuadPart;
	g_ticksAllowed = frequency.QuadPart * kMicrosecondsAFrame / 1000000;
	s_installed = Redirect(kQuitSite, kQuitBytes, reinterpret_cast<UInt32>(&OnQuit)) &&
	              Redirect(kFrameSite, kFrameBytes, reinterpret_cast<UInt32>(&OnFrame));
	if (!s_installed) {
		log("DeletionQueue: refused - could not write the patch");
		return false;
	}
	log("DeletionQueue: installed (%s) at %08X and %08X - %s", g_mode == Mode::Fix ? "fixed" : "probe", kFrameSite,
	    kQuitSite,
	    g_mode == Mode::Fix ? "models that made a moving sound are let go while the game runs, the last ones before "
	                          "the physics shuts down"
	                        : "the queue's length is logged once a minute and nothing is taken out");
	return true;
}

}  // namespace ecf::deletion_queue
