#pragma once

#include "Types.h"

namespace ecf {

// The five bytes of a `call rel32` (opcode E8) or `jmp rel32` (E9) standing at site and going to target.
inline void BuildRelative(UInt8 out[5], UInt8 opcode, UInt32 site, UInt32 target) {
	const UInt32 rel = target - (site + 5);
	out[0] = opcode;
	for (int i = 0; i < 4; ++i) {
		out[1 + i] = static_cast<UInt8>(rel >> (8 * i));
	}
}

constexpr UInt8 kCallOpcode = 0xE8;
constexpr UInt8 kJumpOpcode = 0xE9;

}  // namespace ecf
