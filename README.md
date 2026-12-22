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
happens. When that memory has already been given back to the system, the
game crashes.

**The fix.** When an actor's animations go away in the middle of an action,
the plugin clears the action first, the same way the game clears it in other
places. The actor simply starts its next action fresh.

### 2. An animation that uses a part already thrown away (`StaleBlendInterpolator`, a probe)

**The crash.** A crash logger shows the crash at `0x006C6E0E`, named
`NiControllerSequence_UpdateControlledBlocks` by Crash Logger Improved, with
`NiControllerSequence_Update` and `NiControllerManager_UpdateActiveSequences`
below it. One register holds the name of an animation file where an address
should be. It was seen once, right after loading a save, with a spell's effect
in the player's hand.

**Why.** An animation moves a model through small blending parts. Here the
animation still pointed at a part that had been freed, and the memory already
held something else: a file name.

**What it found (2026-12-04).** The probe named the animation in a test run
that crashed the same way: the spell orb the VR mod OBVR shows in the casting
hand. When a save loads, the game strips the blending parts from everything
hanging in the player's first-person skeleton, so it can set up its own
animations again. The orb hangs there too and kept playing its own animation,
which still pointed at the stripped parts. OBVR now takes the orb away before
the game does that (OBVR branch `orb-load-crash-1204`). So that crash was a
mod's, not the game's. The probe stays: other mods that hang animated models
on a skeleton can run into the same thing.

**What it does.** This is not a fix yet. Each time an animation is about to
use its parts, the plugin checks that each one still is a blending part. When
one is not, it writes a line: the animation, the model it belongs to, what the
memory holds now, and what the part it moves says about who let it go. Then
the game goes on exactly as without the plugin. If it was going to crash, it
still crashes, but the log says why, and the cause can then be fixed.

### 3. A script that removes the next thing in line (`CellScriptWalk`)

**The crash.** A crash logger shows the crash at `0x004CB90A`, in
`TESObjectCELL::RunScripts`. It was seen twice in test flights round the
Imperial City with a large mod list, both times in the same wilderness cell.

**Why.** Every frame the game runs the scripts of the things in the cells
around you, one after the other. Before it runs a script it already notes
which thing comes next. When the script then removes that next thing from the
cell (deletes it, or moves it to another cell), the note points at memory
that was given back, and the game goes on there. The same happens when the
first thing in a cell's line removes itself.

**The fix.** After each script the plugin checks that the line is still as it
was. When it is not, the game goes on with the thing that is really next.
In rare cases the rest of that one cell's scripts wait for the next frame.
Each case gets a line in the log. That a script's removal is what caused the
two crashes is read from the game's code, not yet seen in a run; the log line
will show it.

### 4. An actor that is gone but still on the game's lists (`FreedListedActor`)

**The crash.** Crashes while travelling, at changing places. A crash logger
shows them at `0x006744C2` (`ProcessLists::UpdateMiddleHighList`) or at
`0x004025D2` (the game's memory pool). They were seen in test flights round
the Imperial City, most often on one stretch of the way back, with a large mod
list and once with no other plugin of this author.

**Why.** The game keeps lists of the actors it has to move and think for,
sorted by how closely it follows them. When an actor is removed from the
game, it is taken off the one list it should be on. An actor that stands on
another list stays there as a pointer to freed memory, and the next walk over
that list goes through it.

**The fix.** The moment an actor is removed, the plugin looks through all four
lists and takes it off any that still name it, with the game's own code. Each
case gets a line in the log. That such an actor is what caused these crashes
is read from the game's code; no case came up in about seventy test runs with
the plugin watching, so it is not confirmed.

### 5. Two threads at the list of trees (`TreeListLock`)

**The crash.** A crash logger shows the crash at `0x0078C56C`, with
`0x0078D432` and `0x0055FA7D` below it. It was seen once at Anvil's harbour
(Better Cities), without any other plugin of this author.

**Why.** The game keeps one list of all its tree models. Every frame it goes
through that list to move the trees in the wind. New trees are added to the
same list from the game's loading thread, and nothing makes one wait for the
other. When the list has to grow in the very moment it is being read, the
reader is left with memory that was just given back.

**The fix.** The three places that touch the list (reading it, adding a tree,
removing a tree) take turns. Each time one had to wait, the log gets a line.
In a test flight the loading thread and the main thread met at the list once
in ninety seconds; with the fix the second one waited. It costs nothing that
could be measured: the frame rate of the flight and of the harbour stayed the
same.

### 6. The list that breaks after hours of play (`DeletionQueue`)

**The crash.** The game ends in the middle of play, after one to several
hours, anywhere. A crash logger shows an address in `kernel32.dll` or
`0x006C4671`, with `0x006F9793` (adding to the list) below it.

**Why.** When a sound that moves with a person, an animal or a door ends, the
game puts that thing's model on a list of things to delete later. On the PC
nobody ever deletes them: the list is only cleared when you quit. It can hold
65,520 entries. The next one makes the game copy the whole list into space
for four. In test runs the list grew by about 170 entries a minute standing
in the Imperial City's market, and by about 1,100 a minute in a fast flight.

**The fix.** The list is cleared while you play, a little every frame (never
more than about 0.2 ms), and once more before the game shuts its physics
down on quitting. In a test the list was filled on purpose: without the fix
the game crashed, with it more than 66,000 entries went through. It also
gives back the memory of models that only the list still held.

### 7. A torch taken for a bow (`SavedTorch`)

**The crash.** A guard or another torch bearer goes through a door, or you
leave the place, and the game crashes at `0x004DE2D1`
(`TESObjectREFR::RemoveFlames`), with `0x004787AB` below it.

**Why.** When an actor's clothes and weapons are rebuilt while it holds a
burning torch and puts a bow on its back, the game takes the torch for the
bow and hangs it on the back. When the bow goes, the torch is deleted with
it, but the game still believes the actor holds it.

**The fix.** The torch stays in the hand. A test brings the case about: the
game's own code crashed in one of three runs, with the fix none of five did.
Engine Bug Fixes (Nexus) fixes the same fault (`bInstallBowAndTorch3DFix`);
the two work side by side.

### 8. A menu line that a click deleted (`FreedMenuTile`)

**The crash.** Now and then while clicking through a conversation or a menu.

**Why.** A click can make a menu throw away the line that is now under the
mouse. The game still highlights that line, in memory it already gave back.

**The fix.** The line is left alone. The case came up in a test that drops an
item in the inventory; it did not crash there, so that this fault crashes the
32-bit game is read from its code, not seen.

### 9. An actor moved to another list while the game goes through it (`ProcessListWalk`)

**The crash.** Crashes while travelling, when new land loads. A crash logger
shows them at `0x0067425E` (`ProcessLists::UpdateMiddleHighList`) or at
`0x005E1DD9` with `0x00673CB4` below it. Each was seen once in test flights
round the Imperial City with a large mod list.

**Why.** Every frame the game goes through its lists of actors, and notes the
next entry before it is done with the current one. Meanwhile the loading
thread brings in new land. When an actor there has changes in the save, that
thread moves it from one list to another, and nothing makes one wait for the
other. If the moved actor's entry is the one the game has noted, the game
goes on in memory that was given back and soon belongs to something else.

**The fix.** An entry taken out by the loading thread, or while the game goes
through a list, keeps its memory until the game is through. Adding to and
taking from the lists take turns. In six test flights the loading thread took
an actor out during such a walk twelve times, and none of them crashed: it
has to be the very entry the game goes to next. A test build brings that
about. With the game's own code all three flights crashed, one of them without
OBNG, and read the same wrong value as one of the two crashes. With the fix
none of three did, over 141 such meetings.

Fixes 7 and 8 and the quitting part of 6 go back to faults the
[viblivion](https://github.com/new-coke/viblivion) project found. They were
checked here in the original game's code, and the fixes are written anew.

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
- `[Fixes] StaleBlendInterpolator=2` turns the probe on (the default), `0`
  turns it off. It only writes into the log and changes nothing. Each stale
  part gets one line, not one every frame.
- `[Fixes] CellScriptWalk=1` turns the fix on, `0` leaves the game's own
  code, `2` only writes each case into the log and changes nothing.
- `[Fixes] FreedListedActor=1` and `[Fixes] TreeListLock=1` work the same way:
  `1` on, `0` the game's own code, `2` only writes each case into the log.
- `[Fixes] SavedTorch=1`, `[Fixes] FreedMenuTile=1`, `[Fixes]
  ProcessListWalk=1` and `[Fixes] DeletionQueue=1` work the same way; with `2`, DeletionQueue writes the
  list's length once a minute.
- `[Log] LinesPerMinute=20` is how many lines a fix may write in a minute
  while you play. The ones past that are counted, and the count is written
  with the next line.
- `[Diagnostics] StaleActionSequenceTrace=1` writes a line for every change
  of an actor's animations, whatever its action held. Many lines; only for
  checking.

## The log

`EngineCrashFixes.log` in the game folder says at every start what each fix
did: installed, off, or refused and why. The start before keeps its log as
`EngineCrashFixes.log.prev`, so after a crash the log of the crashed session
is still there.

Each time a fix acts, it writes a line. For example:

```
Stale action sequence (fixed): actor FF000F83 (base 00000FCB), its animations dropped (animation data 1DA2D358 -> 00000000, caller 004E1242) in the middle of action 3 with sequence 5E08ED80 (the old animations', group 36 CastTarget) - action reset to none before the change; afterwards the sequence reads 00000000 (case 4)
```

## Tested

Checked in the game on 2026-11-26, under Proton on Linux, with a test script
(`tests/harness/`). A hostile Dremora mage fights the player, and six times its
3D is rebuilt (xOBSE's Update3D) while it is doing something.

- `StaleActionSequence=2`, only logging: five times the mage's action was left
  pointing at animations that had just been freed, twice in the middle of its
  own spell at the player. The pointer was still there when its new animations
  came.
- `StaleActionSequence=1`: all five were cleared before the old animations
  were freed, and no later change found a freed pointer.
- In all three runs (logging, on, off) the mage went on fighting: it cast 5 to
  7 spells after the first rebuild.

The crash itself was not reproduced. It needs the freed memory to have been
handed back to the system first, which this test does not force. The plugin
has not been run on Windows yet.

The `StaleBlendInterpolator` probe has unit tests only (`tests/`, some of them
against memory that faults). It has not run in the game yet.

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

`ProcessListWalk`'s crash is rare, so a test build forces it: add
`-DECF_LIST_WALK_STRESS=ON` to the DLL's cmake line (`tests/harness/ListWalkStress.h`
says what it does). Never release that build; its log says so at the start.
The route it was flown on, the runs and the addresses are in OBNG's repository,
`knowledge/release-0.2.0-check.md`.

## License

GPL-3.0, see LICENSE.
