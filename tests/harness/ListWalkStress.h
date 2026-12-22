#pragma once

// A test build's help for ProcessListWalk (cmake -DECF_LIST_WALK_STRESS=ON), never in a release: the loading thread's
// removal of an actor's node waits until the walk's next node is that very node, takes it out, and the walk goes on
// 3 ms later. What happens by chance once in some flights then happens many times in one. Included by
// ProcessListWalk.cpp only.

namespace ecf::list_walk::stress {

inline volatile LONG g_wanted = 0;
inline volatile LONG g_met = 0;
inline volatile LONG g_done = 0;
inline volatile LONG g_meetings = 0;
inline LogFn g_stressLog = nullptr;

// On the main thread, before a walk looks at its actor's process level; next: the node the walk goes on at.
inline void __cdecl OnActor(UInt32 next) {
	if (next == 0 || static_cast<UInt32>(g_wanted) != next) {
		return;
	}
	InterlockedExchange(&g_met, 1);
	for (int i = 0; i < 200 && g_done == 0; ++i) {
		Sleep(1);
	}
	Sleep(3);
}

class Meeting {
public:
	Meeting(UInt32 node, bool mainThread) : m_on(!mainThread && node != 0) {
		if (!m_on) {
			return;
		}
		InterlockedExchange(&g_met, 0);
		InterlockedExchange(&g_done, 0);
		InterlockedExchange(&g_wanted, static_cast<LONG>(node));
		const ULONGLONG start = GetTickCount64();
		while (g_met == 0 && GetTickCount64() - start < 60) {
			Sleep(0);
		}
		if (g_met != 0) {
			g_stressLog("ListWalkStress: meeting %d - the walk's next node %08X is taken out now",
			            static_cast<int>(InterlockedIncrement(&g_meetings)), node);
		}
	}
	~Meeting() {
		if (m_on) {
			InterlockedExchange(&g_wanted, 0);
			InterlockedExchange(&g_done, 1);
		}
	}
	Meeting(const Meeting&) = delete;
	Meeting& operator=(const Meeting&) = delete;

private:
	bool m_on;
};

// The walks' calls of MobileObject::GetCurrentProcessType 0x00659A00: the next node is in edi (low) and ebp (middle high).
inline void Install(LogFn log) {
	g_stressLog = log;
	constexpr UInt32 kLevel = 0x00659A00;
	const struct {
		UInt32 site;
		UInt8 pushNext;
	} sites[] = {{0x00673C9A, 0x57}, {0x0067428A, 0x55}};
	for (const auto& s : sites) {
		auto* code = static_cast<UInt8*>(AllocExecutable(32));
		const UInt32 at = reinterpret_cast<UInt32>(code);
		UInt8 expected[5];
		BuildRelative(expected, kCallOpcode, s.site, kLevel);
		if (code == nullptr || !Verify(s.site, expected, sizeof(expected))) {
			log("ListWalkStress: refused at %08X", s.site);
			continue;
		}
		// pushad / push edi|ebp / call OnActor / add esp,4 / popad / jmp GetCurrentProcessType
		code[0] = 0x60;
		code[1] = s.pushNext;
		BuildRelative(code + 2, kCallOpcode, at + 2, reinterpret_cast<UInt32>(&OnActor));
		code[7] = 0x83;
		code[8] = 0xC4;
		code[9] = 0x04;
		code[10] = 0x61;
		BuildRelative(code + 11, kJumpOpcode, at + 11, kLevel);
		UInt8 call[5];
		BuildRelative(call, kCallOpcode, s.site, at);
		SafeWrite(s.site, call, sizeof(call));
	}
	log("ListWalkStress: on - THIS IS A TEST BUILD");
}

}  // namespace ecf::list_walk::stress
