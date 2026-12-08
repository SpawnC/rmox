#!/usr/bin/env bash
set -u
ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT"
pick_rmoxc() {
    for c in /tmp/rmoxc "$ROOT/rmoxc" ./rmoxc; do
        [ -f "$c" ] || continue
        if "$c" --version >/dev/null 2>&1; then
            echo "$c"
            return 0
        fi
    done

    return 1
}

RMOXC="$(pick_rmoxc || true)"

if [ -z "$RMOXC" ]; then
    echo "error: no runnable rmoxc — build with:"
    echo "  gcc -o /tmp/rmoxc src/main.c src/lexer.c src/parser.c src/checker.c src/semantic.c src/ir.c src/runtime/*.c -I src -I src/runtime"
    exit 1
fi

if [ -z "${NASM:-}" ]; then
    for c in "$ROOT/tools/nasm" \
             /tmp/nasm-install/bin/nasm \
             /tmp/nasm-2.16.03/nasm \
             "$(command -v nasm 2>/dev/null || true)" \
             /usr/bin/nasm \
             /usr/local/bin/nasm; do

        if [ -n "$c" ] && [ -f "$c" ] && "$c" -v >/dev/null 2>&1; then
            export NASM="$c"
            break
        fi
    done
fi

OUTDIR="${RMOX_TEST_OUT:-/tmp/rmox_test}"
mkdir -p "$OUTDIR"

echo "rmoxc=$RMOXC"
echo "NASM=${NASM:-<none>}"
echo "outdir=$OUTDIR"
echo

ok=0
fail=0
skip=0
fail_names=()

for f in examples/*.rmx; do
    [ -f "$f" ] || continue

    n=$(basename "$f" .rmx)

    case $n in
        lib_*)
            skip=$((skip + 1))
            continue
            ;;
    esac

    if "$RMOXC" -S "$f" -o "$OUTDIR/${n}.asm" \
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
echo "OK=$ok  FAIL=$fail  SKIP_lib=$skip"

if [ "$fail" -gt 0 ]; then
    echo "failed: ${fail_names[*]}"
fi

echo

GOLDEN=(
    hello
    fib
    e_fold
    e_ptr
    e_string
    e_array
    e_switch
    e_struct
    e_gen
    e_strlen
    e_ptr_arith
    e_strcpy
)

run_ok=0
run_fail=0
run_skip=0

if [ -z "${NASM:-}" ] || ! "$NASM" -v >/dev/null 2>&1; then
    echo "-------- RUN (skipped: no nasm) --------"
    run_skip=${#GOLDEN[@]}
else
    echo "-------- RUN (golden) --------"

    for n in "${GOLDEN[@]}"; do
        f="examples/${n}.rmx"

        if [ ! -f "$f" ]; then
            echo "SKIP missing $n"
            run_skip=$((run_skip + 1))
            continue
        fi

        bin="$OUTDIR/${n}.bin"

        if ! "$RMOXC" "$f" -o "$bin" \
            >"$OUTDIR/${n}.link.out" \
            2>"$OUTDIR/${n}.link.err"; then

            echo "LINK FAIL: $n"
            head -5 "$OUTDIR/${n}.link.err"
            run_fail=$((run_fail + 1))
            continue
        fi

        if [ ! -x "$bin" ]; then
            :
        fi

        "$bin" \
            >"$OUTDIR/${n}.run.out" \
            2>"$OUTDIR/${n}.run.err"

        ec=$?

        if [ "$ec" -ne 0 ]; then
            echo "RUN FAIL: $n (exit $ec)"
            head -5 "$OUTDIR/${n}.run.out" 2>/dev/null
            head -5 "$OUTDIR/${n}.run.err" 2>/dev/null
            run_fail=$((run_fail + 1))
            continue
        fi

        echo "RUN OK: $n"
        run_ok=$((run_ok + 1))
    done
fi

echo
echo "======== SUMMARY ========"
echo "compile: OK=$ok FAIL=$fail SKIP=$skip"
echo "run:     OK=$run_ok FAIL=$run_fail SKIP=$run_skip"

if [ "$fail" -gt 0 ] || [ "$run_fail" -gt 0 ]; then
    exit 1
fi

echo "all good"
exit 0
