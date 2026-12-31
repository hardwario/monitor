#!/usr/bin/env bash
# Fuzzes one target with a corpus kept between runs (plan/features/0082, job `fuzz`; ADR-0152):
#
#   tools/nightly/fuzz.sh <target> <minutes> <corpus directory> <artifact directory>
#
# Needs the linux-fuzz preset built. New inputs go to a temporary directory; afterwards everything
# is merged (-merge=1: only the inputs that add coverage), cut to 50 MB and replaces the corpus
# directory, also after a crash. Crashing inputs go to the artifact directory; the exit code is
# that of the fuzzer. The committed seed corpus is only read.
set -euo pipefail

target="$1"
minutes="$2"
corpus="$3"
artifacts="$4"
root="$(cd "$(dirname "$0")/../.." && pwd)"
max_bytes=$((50 * 1024 * 1024))

# Digits only, without a leading zero (bash would read it as octal).
[[ "$minutes" =~ ^[1-9][0-9]{0,3}$ ]] || { echo "fuzz.sh: bad minutes" >&2; exit 2; }
case "$target" in
http_parser_fuzz | json_rpc_fuzz) library=mcp ;;
catalog_page_fuzz) library=firmware ;;
*)
    echo "fuzz.sh: unknown target" >&2
    exit 2
    ;;
esac
fuzzer="$root/build/linux-fuzz/libs/$library/fuzz/$target"
seeds="$root/libs/$library/fuzz/corpus/$target"
# A debuginfod server makes each symbol lookup block for a long time (ci.yml).
export DEBUGINFOD_URLS=""

mkdir -p "$corpus" "$artifacts"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir "$work/new" "$work/merged"

code=0
"$fuzzer" -max_total_time=$((minutes * 60)) -print_final_stats=1 \
    -artifact_prefix="$artifacts/$target-" "$work/new" "$corpus" "$seeds" || code=$?

# The merge runs the inputs in its own processes and survives one that crashes.
if "$fuzzer" -merge=1 -artifact_prefix="$work/" "$work/merged" "$work/new" "$corpus" "$seeds"; then
    total=0
    # The smallest inputs first: they are the cheapest to run.
    while IFS=$'\t' read -r size file; do
        total=$((total + size))
        if [ "$total" -gt "$max_bytes" ]; then
            rm -f "$file"
        fi
    done < <(find "$work/merged" -type f -printf '%s\t%p\n' | sort -n)
    rm -rf "$corpus"
    mv "$work/merged" "$corpus"
    echo "fuzz.sh: corpus of $target: $(find "$corpus" -type f | wc -l) inputs"
else
    echo "fuzz.sh: the merge failed, the corpus stays as it was" >&2
    [ "$code" -ne 0 ] || code=1
fi
exit "$code"
