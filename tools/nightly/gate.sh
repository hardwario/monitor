#!/usr/bin/env bash
# Decides whether a nightly run has something to test (plan/features/0082, ADR-0531): prints
# "run=true" or "run=false" (for $GITHUB_OUTPUT) on stdout, the reason on stderr.
#
#   tools/nightly/gate.sh <workflow file> <commit> [force]
#
# "run=false" only when the newest scheduled run of the workflow on main that ended with success or
# failure had the same commit. A skipped night is itself a finished run with the conclusion
# success; that is correct: it was skipped because its commit had been tested, so the same commit
# stays skipped and a new one runs. Cancelled runs tested nothing and do not count.
# In doubt (force = "true", gh fails, an unreadable answer) it says "run=true", and it always exits 0.
#
# Environment: GH_TOKEN and GH_REPO for gh; HWIO_NIGHTLY_GH replaces `gh` (tests).
# bash 3.2 (macOS) is enough. A later hil.yml can use the same script with its own file name.
set -uo pipefail

workflow="${1:-}"
commit="${2:-}"
force="${3:-false}"
gh="${HWIO_NIGHTLY_GH:-gh}"

decide() {
    echo "gate: $2" >&2
    echo "run=$1"
    exit 0
}

[ "$force" = "true" ] && decide true "forced"
[ -n "$workflow" ] && [ -n "$commit" ] || decide true "no workflow or commit given"

runs="$("$gh" run list --workflow "$workflow" --branch main --event schedule --status completed \
    --limit 50 --json headSha,conclusion)" || decide true "the earlier runs could not be read"

last="$(printf '%s' "$runs" | python3 -I -c '
import json, sys
for run in json.load(sys.stdin):
    if run["conclusion"] in ("success", "failure"):
        print(run["headSha"])
        break
else:
    print("none")
')" || decide true "the list of earlier runs is not readable"

# Python on Windows ends the line with CR LF.
last="${last%$'\r'}"
if [ "$last" = "$commit" ]; then
    decide false "commit $commit was tested by the last scheduled run"
fi
decide true "commit $commit is new (last tested: $last)"
