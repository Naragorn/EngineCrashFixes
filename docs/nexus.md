# Engine Crash Fixes - the Nexus page

Everything the upload form asks for (the layout of OBNG's `docs/nexusmods-page.md`). The description is BBCode in
`docs/nexus-description.bbcode`. Written 2026-12-06; nothing is published yet - the checklist at the end says what is
open.

## General

| Field | Value |
| --- | --- |
| Game | Oblivion (the 2006 game, not Remastered) |
| Name | `Engine Crash Fixes` |
| Category | Bug Fixes (or Utilities) |
| Language | English |
| Version | 0.2 (four fixes and one probe; 1.0 when more fixes are in) |
| Author | Naragorn |
| Classification | not adult |

**Short description** (shown on the mod card):

> Fixes for crashes in the Oblivion engine, one switch each: 0x005F4406 (Actor_ProcessMagicEffect), 0x004CB90A,
> 0x006744C2 and 0x0078C56C while travelling. An xOBSE plugin, free and open source.

The crash address belongs in the short description: players search for the address their crash logger shows.

## Files tab

`EngineCrashFixes-0.1.zip` (`tools/package-release.sh 0.1`): `OBSE/Plugins/EngineCrashFixes.dll`, `.ini`, the
license and the README as text. Main file.

## Requirements tab

- Nexus: Oblivion Script Extender (xOBSE), mods/37952.
- Recommended beside it, not required: a crash logger (Crash Logger Improved, mods/54527), so a crash has a log.

## Permissions tab

GPL-3.0: the source is on GitHub; others may use it under the GPL. Credit asked for.

## Media tab

A crash fix shows nothing on screen. No film. At most one picture: the log line of a case the fix caught (from the
harness run of 2026-11-26, `artifacts/harness/`), cropped. Nexus pages of crash fixes often go without pictures.

## Changelog

- 0.3 (not packed): four more fixes - ProcessListWalk (0x0067425E, 0x005E1DD9), DeletionQueue (a crash after hours of play; 0x006C4671, 0x006F9793),
  SavedTorch (0x004DE2D1) and FreedMenuTile.
- 0.2: three more fixes - CellScriptWalk (0x004CB90A), FreedListedActor (0x006744C2, 0x004025D2) and TreeListLock
  (0x0078C56C).
- 0.1: first release - StaleActionSequence (the crash at 0x005F4406) and a probe for the crash at 0x006C6E0E.

## Publishing checklist

- [x] Decided (Nadi, 2026-12-06): release now as 0.1, with one fix and the probe.
- [x] `dist/EngineCrashFixes-0.1.zip` (sha256 70113b3d...) packed 2026-12-06 with the MSVC build 4cca4359, the one in
      the Windows game since 2026-12-04 (built from 993e209; ff7b032 after it changed only a comment in the code).
      The Linux game still has e07e1a85 of 2026-11-26, without the probe.
- [ ] The OBVR version that carries the orb fix (branch orb-load-crash-1204), if the page is to name it.
- [ ] The README's "has not been run on Windows yet": both games carry the plugin since 2026-12-02; say what ran on
      Windows, or keep the sentence.
- [x] `dist/EngineCrashFixes-0.2.zip` (sha256 aa9649a3...) packed 2026-12-13 with the clang-cl build of 2026-12-11
      (sha256 b89fcae6..., md5 e90a415b), the one both games carry and every run of 0.2 was made with. No MSVC build
      of 0.2 exists; one would be other bytes than the ones tested.
- [ ] Publishing 0.2 is Nadi's call.
- [ ] 0.3, before it is packed: `ProcessListWalk` (2026-12-22) has run in the harness on Linux only - play it on Windows,
      measure its cost, and add DeletionQueue, SavedTorch, FreedMenuTile and ProcessListWalk to
      `docs/nexus-description.bbcode`, which still describes 0.2. No game carries ProcessListWalk yet.
- [ ] Draft created; short description and BBCode pasted; preview checked.
- [ ] Publish. Then add the Nexus link to README.md and to OBVR's list of companion mods (OBVR's session).
