#!/usr/bin/env bash
set -u
ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT"

pick_rmoxc() {
    for c in "$ROOT/rmoxc" ./rmoxc /tmp/rmoxc; do
        [ -x "$c" ] || continue
        if "$c" --version >/dev/null 2>&1; then
            echo "$c"
            return 0
        fi
    done
    return 1
}

RMOXC="$(pick_rmoxc || true)"
if [ -z "$RMOXC" ]; then
    echo "error: no runnable rmoxc — run: make"
    exit 1
fi

OUTDIR="${RMOX_TEST_OUT:-/tmp/rmox_test}"
mkdir -p "$OUTDIR"

echo "rmoxc=$RMOXC"
echo "outdir=$OUTDIR"
echo

ok=0
fail=0
skip=0
fail_names=()

for f in examples/*.rmx examples/rmh/*.rmx examples/gc/*.rmx examples/hard/*.rmx examples/native/*.rmx; do
    [ -f "$f" ] || continue
    n=$(basename "$f" .rmx)
    case $n in
        lib_*) skip=$((skip + 1)); continue ;;
    esac

    bin="$OUTDIR/${n}.bin"
    if "$RMOXC" "$f" -o "$bin" \
        >"$OUTDIR/${n}.compile.out" \
        2>"$OUTDIR/${n}.compile.err"; then
        ok=$((ok + 1))
    else
        fail=$((fail + 1))
        fail_names+=("$n")
        echo "COMPILE FAIL: $n"
        head -5 "$OUTDIR/${n}.compile.err" 2>/dev/null
    fi
done

echo "-------- COMPILE --------"
echo "OK=$ok  FAIL=$fail  SKIP=$skip"
if [ "$fail" -gt 0 ]; then
    echo "failed: ${fail_names[*]}"
fi
echo

GOLDEN_EXPECT=(
    "e_hello|hello rMox\n"
    "e_arith|13 7 30 3 1\n"
    "e_fib|55\n"
    "e_array|10 30 99\n"
    "e_string|rMox is cool\n"
    "e_if|big\nseven\n"
    "e_for|55\n"
    "e_func|42\n"
)

run_ok=0
run_fail=0
run_skip=0

echo "-------- RUN (golden + output) --------"
for entry in "${GOLDEN_EXPECT[@]}"; do
    n="${entry%%|*}"
    expect="${entry#*|}"
    expect="$(printf '%b' "$expect")"

    f="examples/${n}.rmx"
    if [ ! -f "$f" ]; then
        echo "SKIP missing $n"
        run_skip=$((run_skip + 1))
        continue
    fi
    bin="$OUTDIR/${n}.bin"
    if [ ! -f "$bin" ]; then
        if ! "$RMOXC" "$f" -o "$bin" \
            >"$OUTDIR/${n}.link.out" 2>"$OUTDIR/${n}.link.err"; then
            echo "LINK FAIL: $n"
            head -5 "$OUTDIR/${n}.link.err"
            run_fail=$((run_fail + 1))
            continue
        fi
    fi
    chmod +x "$bin" 2>/dev/null || true
    "$bin" >"$OUTDIR/${n}.run.out" 2>"$OUTDIR/${n}.run.err"
    ec=$?
    if [ "$ec" -ne 0 ]; then
        echo "RUN FAIL: $n (exit $ec)"
        head -5 "$OUTDIR/${n}.run.out" 2>/dev/null
        head -5 "$OUTDIR/${n}.run.err" 2>/dev/null
        run_fail=$((run_fail + 1))
        continue
    fi
    got=$(cat "$OUTDIR/${n}.run.out")
    if [ "$got" != "$expect" ]; then
        echo "OUTPUT FAIL: $n"
        echo "  expected: $(printf '%q' "$expect")"
        echo "  got:      $(printf '%q' "$got")"
        run_fail=$((run_fail + 1))
        continue
    fi
    echo "RUN OK: $n"
    run_ok=$((run_ok + 1))
done

# smoke-run native/ examples (exit 0 only, no output compare)
echo
echo "-------- RUN (native smoke) --------"
smoke_ok=0
smoke_fail=0
for f in examples/native/*.rmx; do
    [ -f "$f" ] || continue
    n=$(basename "$f" .rmx)
    bin="$OUTDIR/${n}.bin"
    [ -f "$bin" ] || continue
    chmod +x "$bin" 2>/dev/null || true
    timeout 3 "$bin" >"$OUTDIR/${n}.run.out" 2>"$OUTDIR/${n}.run.err"
    ec=$?
    if [ "$ec" -eq 0 ]; then
        echo "SMOKE OK: $n"
        smoke_ok=$((smoke_ok + 1))
    else
        echo "SMOKE FAIL: $n (exit $ec)"
        head -3 "$OUTDIR/${n}.run.err" 2>/dev/null
        smoke_fail=$((smoke_fail + 1))
    fi
done

echo
echo "======== SUMMARY ========"
echo "compile: OK=$ok FAIL=$fail SKIP=$skip"
echo "run:     OK=$run_ok FAIL=$run_fail SKIP=$run_skip"
echo "smoke:   OK=$smoke_ok FAIL=$smoke_fail"

if [ "$fail" -gt 0 ] || [ "$run_fail" -gt 0 ] || [ "$smoke_fail" -gt 0 ]; then
    exit 1
fi
echo "all good"
exit 0
