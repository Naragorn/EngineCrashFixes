#!/usr/bin/env python3
"""Runs stale-action-sequence.txt in OBVR's hand-script harness with this build, in one mode, and
checks what EngineCrashFixes.log says.

  python3 tests/harness/run.py probe|fix|off [--dll FILE] [--obvr-dll FILE] [--obvr-repo DIR]

The harness is OBVR's (docs/hand-script-harness.md in that repository): a headless game against
OBVR's stand-in for SteamVR, in a slot of its own (--parallel), with OBVR.dll, this DLL and the
mode's INI put into the slot's plugin folder (--plugin). The run's folder goes under
artifacts/harness/ here. The plugin writes its log into the slot's game folder, which the next run
in that slot makes anew, so this script copies it into the run's folder at once.

What it checks in the plugin's log, by mode:
- every mode: the version line; for probe and fix the "installed" line, for off the "off" line;
  no "refused";
- probe: a case at an unload ("its animations dropped") left pointing at a freed sequence
  ("a sequence that no longer exists"); no "(fixed)" line;
- fix: a case at an unload reset before the change ("reads 00000000"); no "(probe)" line;
- off: no case line at all.
And in OBVR's log, in every mode: between the marks "rebuild1" and "end" the caster still casts
("Spell release: ... for another caster") - it acts with its new animations - and at the mark
"end" it is loaded and alive. The counts of its casts and attack actions there go into the run's
ecf-summary.md, to compare the modes.

  python3 tests/harness/run.py --evaluate RUN_DIR MODE   checks a run folder again, no game started
Exits 0 when the harness run passed and every check held.
"""

from __future__ import annotations

import argparse
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
SCENARIO = HERE / "stale-action-sequence.txt"
PAUSE = Path("/run/media/nadi/Games/Modding/OBVR/artifacts/PAUSE-OBVR-AGENTS")
DEFAULT_OBVR_REPO = Path("/run/media/nadi/Games/Modding/OBVR")
DEFAULT_OBVR_DLL = Path("/run/media/nadi/Games/Modding/OBVR-wt-artifacts/dll-8095bfd-ce28813b/OBVR.dll")


def checks(mode: str, log: list[str], obvr: list[str]) -> list[tuple[bool, str]]:
    """(held, what) for each check of the mode."""
    def has(*parts: str) -> bool:
        return any(all(p in line for p in parts) for line in log)

    cases = [l for l in log if l.startswith("Stale action sequence (")]
    out = [(has("EngineCrashFixes 1 - xOBSE"), "the version line"),
           (not has("StaleActionSequence: refused"), "the fix not refused")]
    if mode == "off":
        out += [(has("StaleActionSequence: off"), "the fix off"),
                (not cases, "no case line")]
    else:
        word = "fixed" if mode == "fix" else "probe"
        out.append((has(f"StaleActionSequence: installed ({word})"), f"installed ({word})"))
    if mode == "probe":
        out += [(has("(probe)", "its animations dropped", "a sequence that no longer exists"),
                 "probe: at an unload the action is left pointing at a freed sequence"),
                (has("(probe)", "new animations attached", "already freed before"),
                 "probe: the freed sequence is still there when the new animations come"),
                (not has("(fixed)"), "probe: nothing fixed")]
    if mode == "fix":
        out += [(has("(fixed)", "its animations dropped", "reset to none", "reads 00000000"),
                 "fix: at an unload the action is reset before the data is freed"),
                (not has("already freed before"), "fix: no later change meets a freed sequence"),
                (not has("(probe)"), "fix: no probe lines")]
    first = mark_index(obvr, "rebuild1")
    end = mark_index(obvr, "end")
    releases = sum("for another caster" in l for l in obvr[first:end]) if first is not None and end else 0
    out.append((releases > 0, f"between rebuild1 and end the caster still casts ({releases} release(s), OBVR.log)"))
    alive = end is not None and any("HandScript: actors - 1 loaded, 0 dead" in l for l in obvr[end:end + 40])
    out.append((alive, "at the mark end the caster is loaded and alive (OBVR.log)"))
    return out


def mark_index(lines: list[str], mark: str) -> int | None:
    return next((i for i, l in enumerate(lines) if f"HandScript: mark {mark} " in l), None)


def activity(obvr: list[str]) -> str:
    """The caster's casts and attack actions after the first rebuild, for comparing the modes."""
    first, end = mark_index(obvr, "rebuild1"), mark_index(obvr, "end")
    if first is None or end is None:
        return "no marks rebuild1 and end in OBVR.log"
    seg = obvr[first:end]
    return (f"between rebuild1 and end: {sum('for another caster' in l for l in seg)} spell release(s), "
            f"{sum('attack action lasted' in l for l in seg)} attack action(s) over")


def newest_run(before: float) -> Path | None:
    runs = [p for p in (ROOT / "artifacts/harness" / SCENARIO.stem).glob("*") if p.is_dir()]
    runs = [p for p in runs if p.stat().st_mtime >= before]
    return max(runs, key=lambda p: p.stat().st_mtime) if runs else None


def main() -> int:
    if len(sys.argv) == 4 and sys.argv[1] == "--evaluate":
        run, mode = Path(sys.argv[2]), sys.argv[3]
        summary = (run / "summary.md").read_text(encoding="utf-8", errors="replace")
        code = 0 if summary.startswith("# stale-action-sequence - PASS") else 1
        return evaluate(run, mode, code)
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("mode", choices=("probe", "fix", "off"))
    parser.add_argument("--dll", default=str(ROOT / "build-linux/EngineCrashFixes.dll"))
    parser.add_argument("--obvr-dll", default=str(DEFAULT_OBVR_DLL))
    parser.add_argument("--obvr-repo", default=str(DEFAULT_OBVR_REPO))
    args = parser.parse_args()
    if PAUSE.exists():
        print(f"{PAUSE} exists: a measuring run is under way - try later")
        return 2
    ini = HERE / args.mode / "EngineCrashFixes.ini"
    for f in (Path(args.dll), Path(args.obvr_dll), ini):
        if not f.is_file():
            print(f"missing: {f}")
            return 2
    if Path(args.obvr_dll).name != "OBVR.dll":
        print("the OBVR DLL must be named OBVR.dll, or the slot keeps the player's beside it")
        return 2
    runner = Path(args.obvr_repo) / "tools/hand-script-run.py"
    command = [sys.executable, str(runner), str(SCENARIO), "--headless", "--no-steamvr", "--parallel",
               "--plugin", args.obvr_dll, "--plugin", args.dll, "--plugin", str(ini),
               "--artifact-root", str(ROOT / "artifacts/harness")]
    print(" ".join(command))
    started = time.time() - 1
    code = subprocess.call(command, cwd=args.obvr_repo)
    run = newest_run(started)
    if run is None:
        print("no run folder - the runner did not start a run")
        return 2
    summary = (run / "summary.md").read_text(encoding="utf-8", errors="replace")
    game = re.search(r"its own game folder (\S+) \(OBVR\.dll", summary)
    if game is None:
        print(f"{run}: no slot game folder in summary.md")
        return 2
    for name in ("EngineCrashFixes.log", "EngineCrashFixes.log.prev"):
        source = Path(game.group(1)) / name
        if source.is_file():
            shutil.copyfile(source, run / name)
    return evaluate(run, args.mode, code)


def evaluate(run: Path, mode: str, code: int) -> int:
    log_path = run / "EngineCrashFixes.log"
    log = log_path.read_text(encoding="utf-8", errors="replace").splitlines() if log_path.is_file() else []
    obvr_path = run / "OBVR.log"
    obvr = obvr_path.read_text(encoding="utf-8", errors="replace").splitlines() if obvr_path.is_file() else []
    results = checks(mode, log, obvr)
    cases = [l for l in log if l.startswith("Stale action sequence (")]
    lines = [f"# stale-action-sequence, mode {mode}", "",
             f"Harness run: {'PASS' if code == 0 else 'FAIL'} (exit {code}), {run}", ""]
    lines += [f"- {'ok  ' if held else 'FAIL'} {what}" for held, what in results]
    lines += ["", f"The caster in OBVR.log {activity(obvr)}"]
    lines += ["", f"Case lines ({len(cases)}):"] + [f"    {l}" for l in cases]
    verdict = code == 0 and all(held for held, _ in results)
    lines += ["", f"Verdict: {'PASS' if verdict else 'FAIL'}"]
    (run / "ecf-summary.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print("\n".join(lines))
    return 0 if verdict else 1


if __name__ == "__main__":
    sys.exit(main())
