#!/usr/bin/env bash
# rMox test runner: compiles AND runs every example, compares stdout + exit code.
#
# Usage:
#   ./test.sh                  run all examples (examples/*.rmx, examples/hard/*.rmx)
#   ./test.sh hard             only tests whose path contains "hard"
#   ./test.sh -j 8             parallel jobs (default: nproc)
#   ./test.sh --compile-only   only compile to asm (no nasm needed)
#   ./test.sh --bless          write/overwrite .expected files from CURRENT output
#   ./test.sh --strict         fail when a test has no .expected file
#
# Per-test sidecar files (next to foo.rmx):
#   foo.expected   expected stdout
#   foo.in         stdin to feed (default: empty)
#   foo.rc         expected exit code (default: 0)
# Names listed in examples/skip.txt (one basename per line, no extension)
# are compiled but not run (use for nondeterministic output, e.g. rand).
#
# Env: RMOXC=/path/to/rmoxc  NASM=/path/to/nasm  RMOX_TEST_OUT=/tmp/rmox_test
#      RMOX_TEST_TIMEOUT=10 (seconds per program)

set -u
ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT"

MODE=run
STRICT=0
JOBS="$(nproc 2>/dev/null || echo 4)"
FILTER=""

while [ $# -gt 0 ]; do
    case "$1" in
        --bless)        MODE=bless ;;
        --compile-only) MODE=compile ;;
        --strict)       STRICT=1 ;;
        -j)             shift; JOBS="${1:-4}" ;;
        -h|--help)      sed -n '2,22p' "$0"; exit 0 ;;
        *)              FILTER="$1" ;;
    esac
    shift
done

# ---- locate rmoxc -----------------------------------------------------------
if [ -z "${RMOXC:-}" ]; then
    for c in "$ROOT/rmoxc" /tmp/rmoxc ./rmoxc; do
        if [ -f "$c" ] && "$c" --version >/dev/null 2>&1; then RMOXC="$c"; break; fi
    done
fi
if [ -z "${RMOXC:-}" ]; then
    echo "error: no runnable rmoxc. Build it first:  make   (or ./build.sh)"
    exit 1
fi

# ---- locate nasm (only needed for run/bless) --------------------------------
if [ "$MODE" != compile ]; then
    if [ -z "${NASM:-}" ]; then
        for c in "$ROOT/tools/nasm" "$(command -v nasm 2>/dev/null || true)" \
                 /usr/bin/nasm /usr/local/bin/nasm; do
            if [ -n "$c" ] && [ -f "$c" ] && "$c" -v >/dev/null 2>&1; then NASM="$c"; break; fi
        done
    fi
    if [ -z "${NASM:-}" ]; then
        echo "error: nasm not found; install it or use --compile-only"
        exit 1
    fi
    export NASM
fi

OUTDIR="${RMOX_TEST_OUT:-/tmp/rmox_test}"
TMO="${RMOX_TEST_TIMEOUT:-10}"
rm -rf "$OUTDIR"; mkdir -p "$OUTDIR"
export RMOXC OUTDIR TMO MODE STRICT ROOT

SKIPFILE="$ROOT/examples/skip.txt"
export SKIPFILE

# ---- one test ---------------------------------------------------------------
# prints one line: "<STATUS> <path> [detail]"
run_one() {
    f="$1"
    n="$(basename "$f" .rmx)"
    base="${f%.rmx}"
    tag="$(echo "$f" | tr '/' '_')"
    pre="$OUTDIR/$tag"

    if [ "$MODE" = compile ]; then
        if "$RMOXC" -S "$f" -o "$pre.asm" >"$pre.cout" 2>"$pre.cerr"; then
            echo "PASS $f"
        else
            echo "FAIL $f compile error: $(head -1 "$pre.cerr")"
        fi
        return
    fi

    if ! "$RMOXC" "$f" -o "$pre.bin" >"$pre.cout" 2>"$pre.cerr"; then
        echo "FAIL $f compile/link error: $(head -1 "$pre.cerr")"
        return
    fi

    if [ -f "$SKIPFILE" ] && grep -qxF "$n" "$SKIPFILE" 2>/dev/null; then
        echo "SKIP $f (in skip.txt)"
        return
    fi

    stdin=/dev/null
    [ -f "$base.in" ] && stdin="$base.in"

    timeout "$TMO" "$pre.bin" <"$stdin" >"$pre.out" 2>"$pre.err"
    rc=$?

    if [ "$rc" -eq 124 ]; then
        echo "FAIL $f timeout (>${TMO}s)"
        return
    fi

    if [ "$MODE" = bless ]; then
        cp "$pre.out" "$base.expected"
        if [ "$rc" -ne 0 ]; then echo "$rc" >"$base.rc"; else rm -f "$base.rc"; fi
        echo "BLESS $f (rc=$rc)"
        return
    fi

    want_rc=0
    [ -f "$base.rc" ] && want_rc="$(tr -d '[:space:]' <"$base.rc")"

    if [ "$rc" -ne "$want_rc" ]; then
        echo "FAIL $f exit code $rc, expected $want_rc"
        return
    fi

    if [ -f "$base.expected" ]; then
        if cmp -s "$pre.out" "$base.expected"; then
            echo "PASS $f"
        else
            echo "FAIL $f stdout differs (diff $base.expected $pre.out)"
        fi
    else
        if [ "$STRICT" -eq 1 ]; then
            echo "FAIL $f no .expected file (run ./test.sh --bless after checking output)"
        else
            echo "NOEXP $f (ran OK, exit $rc, output not verified)"
        fi
    fi
}
export -f run_one

# ---- collect tests ----------------------------------------------------------
LIST="$OUTDIR/list.txt"
{
    ls examples/*.rmx examples/hard/*.rmx 2>/dev/null
} | grep -v '/lib_' | { [ -n "$FILTER" ] && grep -F -- "$FILTER" || cat; } >"$LIST"

total="$(wc -l <"$LIST" | tr -d ' ')"
if [ "$total" -eq 0 ]; then echo "no tests matched"; exit 1; fi

echo "rmoxc = $RMOXC"
[ "$MODE" != compile ] && echo "nasm  = $NASM"
echo "mode  = $MODE, jobs = $JOBS, tests = $total"
echo

RESULTS="$OUTDIR/results.txt"
xargs -P "$JOBS" -I{} bash -c 'run_one "$1"' _ {} <"$LIST" >"$RESULTS"

# ---- summary ----------------------------------------------------------------
pass=$(grep -c '^PASS'  "$RESULTS")
fail=$(grep -c '^FAIL'  "$RESULTS")
skip=$(grep -c '^SKIP'  "$RESULTS")
noexp=$(grep -c '^NOEXP' "$RESULTS")
bless=$(grep -c '^BLESS' "$RESULTS")

grep '^FAIL' "$RESULTS" | sort

echo
echo "======== SUMMARY ========"
echo "total=$total  pass=$pass  fail=$fail  skip=$skip  unverified=$noexp  blessed=$bless"

if [ "$MODE" = bless ]; then
    echo
    echo "Wrote .expected files from current output. REVIEW THEM before committing:"
    echo "a blessed wrong answer becomes a passing test."
    exit 0
fi

if [ "$noexp" -gt 0 ]; then
    echo "note: $noexp tests have no .expected file (only exit code was checked)."
fi

if [ "$fail" -gt 0 ]; then exit 1; fi
echo "all good"
exit 0
