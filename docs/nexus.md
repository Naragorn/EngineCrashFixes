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
| Version | 0.1 (one fix and one probe; 1.0 when more fixes are in) |
| Author | Naragorn |
| Classification | not adult |

**Short description** (shown on the mod card):

> Fixes for crashes in the Oblivion engine, one switch each. First: the crash at 0x005F4406
> (Actor_ProcessMagicEffect) after a load or cell change. An xOBSE plugin, free and open source.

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

- 0.1: first release - StaleActionSequence (the crash at 0x005F4406) and a probe for the crash at 0x006C6E0E.

## Publishing checklist

- [ ] Nadi's call: release now with one fix and the probe, or wait for the fix of 0x006C6E0E (the Windows session's
      probe, branch probe-blendinterp-1203).
- [ ] The README's "has not been run on Windows yet": both games carry the plugin since 2026-12-02; say what ran on
      Windows, or keep the sentence.
- [ ] `tools/package-release.sh 0.1` with the DLL that is in both games.
- [ ] Draft created; short description and BBCode pasted; preview checked.
- [ ] Publish. Then add the Nexus link to README.md and to OBVR's list of companion mods (OBVR's session).
