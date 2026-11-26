// The bytes the StaleActionSequence patch writes (src/fixes/SetAnimDataStub.cpp and the entry detour
// of src/EntryDetour.cpp at SetAnimData): the capture stub, the jump at the entry and the trampoline.
// The expected bytes were worked out by hand - a rel32 is target - (instruction end), modulo 2^32 -
// and each one carries that arithmetic in a comment.

#include <cstdio>

#include "EntryDetour.h"
#include "fixes/SetAnimDataStub.h"
#include "fixes/StaleActionSequenceLogic.h"

namespace {

int g_failures = 0;

void Check(bool condition, const char* what) {
	std::printf("  %s  %s\n", condition ? "ok  " : "FAIL", what);
	if (!condition) {
		++g_failures;
	}
}

void CheckBytes(const UInt8* actual, const UInt8* expected, UInt32 size, const char* what) {
	for (UInt32 i = 0; i < size; ++i) {
		if (actual[i] != expected[i]) {
			std::printf("  FAIL  %s: byte %u is %02X, expected %02X\n", what, i, actual[i], expected[i]);
			++g_failures;
			return;
		}
	}
	std::printf("  ok    %s\n", what);
}

void TestStub() {
	std::printf("The capture stub\n");
	UInt8 buffer[32] = {};
	const UInt32 size = ecf::stale_action::BuildCaptureStub(buffer, sizeof(buffer), 0x20000000, 0x30000000);
	Check(size == ecf::stale_action::kCaptureStubLength && size == 22, "22 bytes");
	// The call sits at 0x2000000B and ends at 0x20000010: 0x30000000 - 0x20000010 = 0x0FFFFFF0.
	const UInt8 expected[22] = {0x55,                          // push ebp
	                            0x56,                          // push esi
	                            0xFF, 0x74, 0x24, 0x08,        // push dword [esp+8]: the return address
	                            0xFF, 0x74, 0x24, 0x10,        // push dword [esp+10h]: the new data
	                            0x51,                          // push ecx: the process
	                            0xE8, 0xF0, 0xFF, 0xFF, 0x0F,  // call the handler
	                            0x83, 0xC4, 0x14,              // add esp, 14h
	                            0xC2, 0x04, 0x00};             // ret 4
	CheckBytes(buffer, expected, sizeof(expected), "push ebp, esi, the return address, the data, ecx; call; pop; ret 4");

	// Above 2 GB (a 4 GB patched game hands such memory out): 0x10000000 - 0xC0000010 wraps to
	// 0x4FFFFFF0.
	UInt8 high[32] = {};
	ecf::stale_action::BuildCaptureStub(high, sizeof(high), 0xC0000000, 0x10000000);
	const UInt8 highCall[5] = {0xE8, 0xF0, 0xFF, 0xFF, 0x4F};
	CheckBytes(high + 11, highCall, sizeof(highCall), "a stub above 2 GB reaches a handler below it");

	UInt8 small[21] = {};
	Check(ecf::stale_action::BuildCaptureStub(small, sizeof(small), 0x20000000, 0x30000000) == 0,
	      "too small a buffer: nothing built");
}

void TestEntry() {
	std::printf("The entry and the trampoline\n");
	using ecf::stale_action::kDisplacedLength;
	using ecf::stale_action::kSetAnimData;
	using ecf::stale_action::kSetAnimDataBytes;
	UInt8 patch[8] = {};
	const UInt32 patchSize = ecf::BuildEntryPatch(patch, sizeof(patch), kSetAnimData, 0x20000000, kDisplacedLength);
	// jmp from 0x0064FFF0, ending at 0x0064FFF5: 0x20000000 - 0x0064FFF5 = 0x1F9B000B.
	const UInt8 expectedPatch[5] = {0xE9, 0x0B, 0x00, 0x9B, 0x1F};
	Check(patchSize == 5, "the patch is five bytes: exactly push ebx and mov ebx,[esp+8]");
	CheckBytes(patch, expectedPatch, sizeof(expectedPatch), "jmp to the stub");

	UInt8 trampoline[16] = {};
	const UInt32 trampolineSize = ecf::BuildEntryTrampoline(trampoline, sizeof(trampoline), 0x21000000, kSetAnimData,
	                                                        kSetAnimDataBytes, kDisplacedLength);
	// The jump back sits at 0x21000005 and ends at 0x2100000A: 0x0064FFF5 - 0x2100000A = 0xDF64FFEB.
	const UInt8 expectedTrampoline[10] = {0x53, 0x8B, 0x5C, 0x24, 0x08, 0xE9, 0xEB, 0xFF, 0x64, 0xDF};
	Check(trampolineSize == 10, "the trampoline: the five moved bytes and a jump");
	CheckBytes(trampoline, expectedTrampoline, sizeof(expectedTrampoline),
	           "push ebx; mov ebx,[esp+8]; jmp 0x0064FFF5 (push esi follows)");
}

}  // namespace

int main() {
	TestStub();
	TestEntry();
	if (g_failures != 0) {
		std::printf("%d check(s) failed\n", g_failures);
		return 1;
	}
	std::printf("all checks passed\n");
	return 0;
}
