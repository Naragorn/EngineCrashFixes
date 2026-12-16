#!/usr/bin/env bash
# Runs one hand script in OBVR's harness with this build of EngineCrashFixes.dll and keeps the plugin's log
# beside the run's own files.
#
#   tests/harness/run-scenario.sh <scenario.txt> [Fix=value ...] [-- runner arguments]     e.g. saved-torch.txt SavedTorch=2
#
# The INI is the plugin's own with the named [Fixes] keys changed. The run takes a slot of its own
# (--parallel), so the player's game is not touched. OBVR_REPO and ECF_DLL name another OBVR checkout or DLL.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../.." && pwd)"
obvr="${OBVR_REPO:-$HOME/Projects/OBVR}"
dll="${ECF_DLL:-$root/build-linux/EngineCrashFixes.dll}"
scenario="$1"; shift
[[ -f "$scenario" ]] || scenario="$here/$scenario"
scenario="$(realpath "$scenario")"
name="$(basename "$scenario" .txt)"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cp "$root/EngineCrashFixes.ini" "$work/"
while [[ $# -gt 0 && "$1" != -- ]]; do
	pair="$1"; shift
	grep -q "^${pair%%=*}=" "$work/EngineCrashFixes.ini" || { echo "no key ${pair%%=*} in the INI" >&2; exit 2; }
	sed -i "s|^${pair%%=*}=.*|$pair|" "$work/EngineCrashFixes.ini"
done
# The scenario's batch files, and with ECF_FULL_QUIT=1 the game's own shutdown (Oblivion Display Tweaks' fast exit
# ends the process before it).
[[ "${1:-}" == -- ]] && shift
extra=("$@")
for bat in "$here"/bat/*.txt; do extra+=(--game-file "$bat"); done
[[ "${ECF_FULL_QUIT:-1}" == 1 ]] && extra+=(--plugin-set "oblivion_display_tweaks.ini:Main:bFastExit=0")
# Engine Bug Fixes (Nexus) mends SavedTorch's fault too: its fix is off, so the game's own code is met. Its
# ShutdownCTDFix stays on - without it every quit crashed at 0x0041E232 (2026-12-15), another fault.
extra+=(--plugin-set "EngineBugFixes.ini:Fix:bInstallBowAndTorch3DFix=0")
before="$(date +%s)"
code=0
(cd "$obvr" && python3 tools/hand-script-run.py "$scenario" --headless --no-steamvr --parallel ${ECF_LIGHT---light} \
	--plugin "$dll" --plugin "$work/EngineCrashFixes.ini" "${extra[@]}" --artifact-root "$root/artifacts/harness") || code=$?
run="$(find "$root/artifacts/harness/$name" -mindepth 1 -maxdepth 1 -type d -newermt "@$before" | sort | tail -1)"
[[ -n "$run" ]] || { echo "no run folder" >&2; exit 2; }
game="$(grep -oP 'its own game folder \K\S+' "$run/summary.md" | head -1)"
cp "$game/EngineCrashFixes.log" "$run/"
cp "$work/EngineCrashFixes.ini" "$run/EngineCrashFixes-used.ini"
echo "== $run (harness exit $code)"
grep -E "SavedTorch|FreedMenuTile|DeletionQueue|refused" "$run/EngineCrashFixes.log" || true
exit "$code"
