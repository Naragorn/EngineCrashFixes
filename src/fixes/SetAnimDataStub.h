#pragma once

#include "Types.h"

namespace ecf::stale_action {

// The code SetAnimData's entry jumps to. It hands the handler what only the registers know - who
// called (the return address) and the caller's esi and ebp, one of which holds the reference for
// the two known callers - and then returns to the caller the way the original does (ret 4):
//
//   push ebp                ; the caller's ebp           (argument 5)
//   push esi                ; the caller's esi           (argument 4)
//   push dword [esp+8]      ; the return address          (argument 3)
//   push dword [esp+10h]    ; the new animation data      (argument 2)
//   push ecx                ; the process                 (argument 1)
//   call handler            ; cdecl: it calls the original itself, through the trampoline
//   add esp, 14h
//   ret 4
//
// ebx, esi, edi and ebp come back as they were: the stub only pushes them, the handler and the
// original keep them (callee-saved). eax, ecx and edx are free in the original's contract too, and
// neither caller reads eax after the call (0x004D83FD sets it, 0x004E1242 jumps past it).
//
// Writes the stub at buffer for stubAddress; answers its length, or 0 when it does not fit.
UInt32 BuildCaptureStub(UInt8* buffer, UInt32 capacity, UInt32 stubAddress, UInt32 handlerAddress);

// The stub's length, for the buffer.
constexpr UInt32 kCaptureStubLength = 22;

}  // namespace ecf::stale_action
