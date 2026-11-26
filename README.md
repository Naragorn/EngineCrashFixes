# Engine Crash Fixes

Fixes for crashes in the Oblivion (2006) engine, as one xOBSE plugin. Each fix
has its own switch. More fixes will be added over time.

## The fixes

### 1. A caster's action after its animations are gone (`StaleActionSequence`)

**The crash.** A crash logger shows the crash at `0x005F4406`, named
`Actor_ProcessMagicEffect+0x26` by Crash Logger Improved, with `sub_5FAAE0`
right below it. It can come after a load or a cell change. The crash this fix
was made for came when the player was sent to jail while a hostile
spellcaster nearby had a spell ready; the log's `esi` named that caster.

**Why.** Every actor remembers the animation of what it is doing right now,
for example a spell being cast. When the game throws the actor's animations
away or builds them anew (its 3D is unloaded on a cell change, or a script
rebuilds it), it forgets to clear that memory. The actor then points at an
animation that no longer exists. The next time the actor has a spell ready,
the game looks at that animation. Usually it reads leftovers and nothing
happens. When that memory has already been given back to Windows, the game
crashes.

**The fix.** When an actor's animations go away in the middle of an action,
the plugin clears the action first, the same way the game clears it in other
places. The actor simply starts its next action fresh.

## Install

Needs [xOBSE](https://github.com/llde/xOBSE) and Oblivion 1.2.0.416 (tested
with the Steam version). Install with your mod manager, or drop
`EngineCrashFixes.dll` and `EngineCrashFixes.ini` into `Data\OBSE\Plugins\`.
To remove it, delete them.

## Settings

`EngineCrashFixes.ini` next to the DLL:

- `[Fixes] StaleActionSequence=1` turns the fix on, `0` leaves the game's own
  code, `2` only writes each case into the log and changes nothing. Use 2 to
  see whether it happens in your game.
- `[Log] LinesPerMinute=20` is how many lines a fix may write in a minute
  while you play. The ones past that are counted, and the count is written
  with the next line.

## The log

`EngineCrashFixes.log` in the game folder says at every start what each fix
did: installed, off, or refused and why. The start before keeps its log as
`EngineCrashFixes.log.prev`, so after a crash the log of the crashed session
is still there.

Each time a fix acts, it writes a line. For example:

```
Stale action sequence (fixed): actor 140045D6 (base 140040EE), its animations dropped (animation data 2A3B4C50 -> 00000000, caller 004E1242) in the middle of action 2 with sequence 251AD9B4 (the old animations', group 34 CastSelf) - action reset to none before the change; afterwards the sequence reads 00000000 (case 3)
```

## Compatibility

- Oblivion 1.2.0.416 only. The plugin checks the version, and the bytes at
  every spot it patches. If another plugin already patched a spot, or the
  game is another version, it leaves that spot alone and the log says so.
- It changes nothing about how the game plays. Only an actor whose
  animations are being thrown away loses the action it was in.

## Reporting a problem

Report it where you downloaded the mod. Please include:

- `EngineCrashFixes.log` and `EngineCrashFixes.log.prev` from the game folder,
- the crash logger's log, if the game crashed,
- what you did right before it happened,
- your list of OBSE plugins (`Data\OBSE\Plugins`).

## Building

32-bit MSVC, CMake 3.20 or newer:

```
cmake -B build-win -G Ninja -DCMAKE_BUILD_TYPE=Release .
cmake --build build-win
ctest --test-dir build-win
```

On Linux, `tools/build-linux.sh` runs the tests natively (clang++ -m32) and
builds the DLL with clang-cl against an xwin winsysroot (see
`cmake/toolchain-linux-clang-cl.cmake`). `tools/package-release.sh <version>`
packs the release zip into `dist/`. `tests/harness/` has the in-game check of
the first fix.

## License

GPL-3.0, see LICENSE.
