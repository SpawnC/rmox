#!/usr/bin/env bash
set -eu

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

if [ ! -x ./rmoxc ]; then
    echo "error: no runnable rmoxc — run: make" >&2
    exit 1
fi

# Fresh outputs prevent stale binaries and logs from masking a failed test.
OUTDIR="$(mktemp -d "${TMPDIR:-/tmp}/rmox_ra.XXXXXX")"
echo "outdir=$OUTDIR"

# Only deterministic, no-input examples. Keep this list explicit as the
# examples directory may acquire programs with nondeterministic output.
CASES=(
    e_arith e_array e_assign e_bool e_cmp e_fact e_fib e_for e_func e_hello
    e_if e_logic e_loop_break e_max e_multi_args e_nested e_return e_string
    e_sum_array e_while
)

# The default path must not inherit an enabled allocator from the caller.
unset RMOX_RA
ok=0
for n in "${CASES[@]}"; do
    f="examples/${n}.rmx"
    if [ ! -f "$f" ]; then
        echo "MISSING: $f" >&2
        exit 1
    fi
    for mode in stack ra; do
        prefix="$OUTDIR/$n.$mode"
        mode_env=(env -u RMOX_RA)
        if [ "$mode" = ra ]; then
            mode_env=(env RMOX_RA=1)
        fi
        if ! "${mode_env[@]}" ./rmoxc "$f" -o "$prefix.bin" \
                >"$prefix.compile.out" 2>"$prefix.compile.err"; then
            echo "COMPILE FAIL: $n ($mode); see $prefix.compile.err" >&2
            exit 1
        fi
        if ! timeout 5 "$prefix.bin" >"$prefix.run.out" 2>"$prefix.run.err"; then
            echo "RUN FAIL: $n ($mode); see $prefix.run.err" >&2
            exit 1
        fi
    done
    for stream in out err; do
        if ! cmp -s "$OUTDIR/$n.stack.run.$stream" "$OUTDIR/$n.ra.run.$stream"; then
            echo "OUTPUT MISMATCH: $n ($stream); see $OUTDIR" >&2
            exit 1
        fi
    done
    echo "RA MATCH: $n"
    ok=$((ok + 1))
done
echo "RA differential: $ok/${#CASES[@]} matched"
