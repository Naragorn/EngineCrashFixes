#pragma once

// [Fixes] DeletionQueue: the models that made a moving sound are let go of while the game runs, and
// the last ones before the physics shuts down.
//
// What the game does (Oblivion 1.2.0.416): when a sound that moves with an object ends, the sound
// manager puts the object's model into a queue that holds a reference to it (Add 0x006F9710, called at
// 0x006AA924, 0x006AAA2A, 0x006AC2B3 and 0x006AC502 and nowhere else). The queue is a static NiTArray at
// 0x00B252E8 under the critical section at 0x00B3F400. Nothing empties it while the game runs: its
// only other user is ClearAll 0x006F96B0, called once, in the shutdown (0x0040F4FE). The Xbox version
// retires some of it every frame. Three things follow:
//
//  - The array counts in 16 bits and grows by 20. The 65,520th entry makes it ask for 65,540 places, which
//    it stores as 4 (SetSize 0x006C4510, the word at +8): it allocates four and then copies all 65,520 into
//    them. The game ends there, whatever the player was doing. (read; measured 2026-12-15 by filling the
//    queue in a test build: an access violation under 0x006C4677, called from Add; with the fix 66,236
//    entries went through.) The queue grew by about 170 entries a minute in the Market District and by
//    about 1,100 a minute in a fast flight round the Imperial City: one to six hours of play.
//  - Every actor, door or creature that made such a sound keeps its whole model in memory until the
//    game ends, however long ago it was unloaded. (read; after two minutes of that flight 58 models were held
//    by nothing but the queue)
//  - After ClearAll the shutdown goes on to TES::~TES 0x004466F0, which puts the sounds still moving into
//    the queue again (PurgeMovingSounds, 0x00446811) and then shuts Havok down (0x00446961). The models
//    queued there are deleted later, by the array's own destructor at the process's end, with physics
//    objects whose world is gone: a crash on quitting. (read; found by the viblivion project)
//
// The fix takes entries off the queue's end each frame on the main thread, and empties it once more
// before the physics goes. Plain values only (DeletionQueueTest).

#include <cstdint>

namespace ecf::deletion_queue {

enum class Mode : uint8_t { Off, Fix, Probe };

constexpr Mode ModeOf(int key) {
	return key == 1 ? Mode::Fix : key == 2 ? Mode::Probe : Mode::Off;
}

constexpr uint32_t kArray = 0x00B252E8;    // mov ecx,0xB252E8 at 0x006F96C8
constexpr uint32_t kLock = 0x00B3F400;     // push 0xB3F400 at 0x006F96B0, EnterCriticalSection
constexpr uint32_t kClearAll = 0x006F96B0; // cdecl, no argument

// The main loop's step calls the model loader's update once a frame, in menus too.
constexpr uint32_t kFrameSite = 0x0040D8D8;
constexpr uint8_t kFrameBytes[] = {0xE8, 0xB3, 0x5C, 0x02, 0x00};
constexpr uint32_t kFrameTarget = 0x00433590;  // thiscall, no argument
// TES::~TES calls the physics' shutdown.
constexpr uint32_t kQuitSite = 0x00446961;
constexpr uint8_t kQuitBytes[] = {0xE8, 0x6A, 0xD3, 0x0E, 0x00};
constexpr uint32_t kQuitTarget = 0x00533CD0;  // cdecl, no argument

// NiTArray as the game has it: size is the index past the last entry, used the count of entries not null.
#pragma pack(push, 1)
struct Array {
	uint32_t vtable;
	uint32_t entries;
	uint16_t capacity;
	uint16_t size;
	uint16_t used;
	uint16_t growBy;
};
#pragma pack(pop)
static_assert(sizeof(Array) == 0x10, "NiTArray is 16 bytes");

// Takes the last entry off the array, keeping its counts as NiTArray::RemoveAt does; 0 when it is
// empty. The caller owns the reference the array held. slots: the memory at array.entries.
inline uint32_t TakeLast(Array& array, uint32_t* slots) {
	while (array.size != 0) {
		const uint32_t index = --array.size;
		const uint32_t object = slots[index];
		if (object != 0) {
			slots[index] = 0;
			--array.used;
			return object;
		}
	}
	return 0;
}

// Whether a frame takes another entry: always one, more only while it has time left. A long queue (the
// first frames after a load, when hundreds of sounds end at once) is worked off over frames.
constexpr bool GoesOn(uint32_t taken, int64_t ticksSpent, int64_t ticksAllowed) {
	return taken == 0 || ticksSpent < ticksAllowed;
}

constexpr int kMicrosecondsAFrame = 200;

}  // namespace ecf::deletion_queue
