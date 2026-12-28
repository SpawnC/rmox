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


# optional aarch64 smoke (object always; run only with cross+qemu)
echo
echo "-------- AArch64 --------"
a64_obj_ok=0
a64_obj_fail=0
a64_run_ok=0
a64_run_fail=0
a64_skip_run=0
has_a64_cc=0
has_qemu=0
command -v aarch64-linux-gnu-gcc >/dev/null 2>&1 && has_a64_cc=1
command -v aarch64-unknown-linux-gnu-gcc >/dev/null 2>&1 && has_a64_cc=1
command -v qemu-aarch64 >/dev/null 2>&1 && has_qemu=1
command -v qemu-aarch64-static >/dev/null 2>&1 && has_qemu=1

for n in e_hello e_arith e_fib e_func; do
    f="examples/${n}.rmx"
    [ -f "$f" ] || continue
    obj="$OUTDIR/${n}.a64.o"
    if "$RMOXC" "$f" -target aarch64 -c -o "$obj" \
        >"$OUTDIR/${n}.a64.obj.out" 2>"$OUTDIR/${n}.a64.obj.err"; then
        a64_obj_ok=$((a64_obj_ok + 1))
        echo "A64 OBJ OK: $n"
    else
        a64_obj_fail=$((a64_obj_fail + 1))
        echo "A64 OBJ FAIL: $n"
        head -3 "$OUTDIR/${n}.a64.obj.err" 2>/dev/null
        continue
    fi
    if [ "$has_a64_cc" -eq 0 ] || [ "$has_qemu" -eq 0 ]; then
        a64_skip_run=$((a64_skip_run + 1))
        continue
    fi
    bin="$OUTDIR/${n}.a64.bin"
    if "$RMOXC" "$f" -target aarch64 -o "$bin" \
        >"$OUTDIR/${n}.a64.link.out" 2>"$OUTDIR/${n}.a64.link.err" \
        && timeout 5 "$RMOXC" "$f" -target aarch64 -run \
        >"$OUTDIR/${n}.a64.run.out" 2>"$OUTDIR/${n}.a64.run.err"; then
        a64_run_ok=$((a64_run_ok + 1))
        echo "A64 RUN OK: $n"
    else
        a64_run_fail=$((a64_run_fail + 1))
        echo "A64 RUN FAIL: $n"
        head -3 "$OUTDIR/${n}.a64.link.err" 2>/dev/null
        head -3 "$OUTDIR/${n}.a64.run.err" 2>/dev/null
    fi
done
if [ "$has_a64_cc" -eq 0 ]; then
    echo "(no aarch64-*-gcc — object-only checks)"
fi

echo
echo "======== SUMMARY ========"
echo "compile: OK=$ok FAIL=$fail SKIP=$skip"
echo "run:     OK=$run_ok FAIL=$run_fail SKIP=$run_skip"
echo "smoke:   OK=$smoke_ok FAIL=$smoke_fail"
echo "a64 obj: OK=$a64_obj_ok FAIL=$a64_obj_fail"
echo "a64 run: OK=$a64_run_ok FAIL=$a64_run_fail SKIP=$a64_skip_run"

if [ "$fail" -gt 0 ] || [ "$run_fail" -gt 0 ] || [ "$smoke_fail" -gt 0 ] || [ "${a64_obj_fail:-0}" -gt 0 ] || [ "${a64_run_fail:-0}" -gt 0 ]; then
    exit 1
fi
echo "all good"
exit 0
