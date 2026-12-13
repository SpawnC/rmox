#!/bin/sh
set -e

usage() {
    cat <<'U'
rmh — rMox helper 2.1

Usage:
  rmh init [name]     create rmox.toml + src/main.rmx
  rmh build [out]     compile entry from rmox.toml
  rmh run [-- args]   build to temp and execute
  rmh add <path>      vendor local package into deps/
  rmh info            show manifest
  rmh check           verify entry exists and rmoxc is available
  rmh version         print rmh version
  rmh help            this text

Manifest (rmox.toml):
  name    = "app"
  version = "0.1.0"
  entry   = "src/main.rmx"
  # optional:
  # native = true
  # [deps]
  # util = { path = "../util" }
U
}

die() { echo "rmh: $*" >&2; exit 1; }

toml_get() {
    key=$1
    file=${2:-rmox.toml}
    [ -f "$file" ] || return 1
    grep -E "^[[:space:]]*$key[[:space:]]*=" "$file" 2>/dev/null | head -1 | \
        sed 's/^[^=]*=[[:space:]]*//' | sed 's/^"//;s/"[[:space:]]*$//;s/^'"'"'//;s/'"'"'[[:space:]]*$//'
}

find_rmoxc() {
    if command -v rmoxc >/dev/null 2>&1; then
        command -v rmoxc
        return
    fi
    if [ -x ./rmoxc ]; then echo ./rmoxc; return; fi
    if [ -x ./build/rmoxc ]; then echo ./build/rmoxc; return; fi
    if [ -n "$RMOXC" ] && [ -x "$RMOXC" ]; then echo "$RMOXC"; return; fi
    die "rmoxc not found (PATH, ./rmoxc, or RMOXC=)"
}

cmd_init() {
    name=${1:-app}
    if [ -f rmox.toml ]; then die "rmox.toml already exists"; fi
    cat > rmox.toml <<T
name = "$name"
version = "0.1.0"
entry = "src/main.rmx"
T
    mkdir -p src deps
    if [ ! -f src/main.rmx ]; then
        cat > src/main.rmx <<'M'
func main() {
    print("hello from rmh\n");
    return 0;
}
M
    fi
    echo "rmh: created rmox.toml, src/main.rmx, deps/"
}

cmd_build() {
    [ -f rmox.toml ] || die "no rmox.toml (run: rmh init)"
    ENTRY=$(toml_get entry || true)
    ENTRY=${ENTRY:-src/main.rmx}
    [ -f "$ENTRY" ] || die "entry not found: $ENTRY"
    OUT=${1:-a.out}
    RMOXC=$(find_rmoxc)
    NATIVE=$(toml_get native || true)
    EXTRA=""
    if [ "$NATIVE" = "true" ] || [ "$NATIVE" = "1" ]; then
        EXTRA="-native"
    fi
    echo "rmh: $RMOXC $EXTRA $ENTRY -o $OUT"
    # shellcheck disable=SC2086
    $RMOXC $EXTRA "$ENTRY" -o "$OUT"
    echo "rmh: ok -> $OUT"
}

cmd_run() {
    [ -f rmox.toml ] || die "no rmox.toml (run: rmh init)"
    ENTRY=$(toml_get entry || true)
    ENTRY=${ENTRY:-src/main.rmx}
    RMOXC=$(find_rmoxc)
    NATIVE=$(toml_get native || true)
    EXTRA=""
    if [ "$NATIVE" = "true" ] || [ "$NATIVE" = "1" ]; then
        EXTRA="-native"
    fi
    OUT="/tmp/rmh_run_$$"
    # shellcheck disable=SC2086
    $RMOXC $EXTRA "$ENTRY" -o "$OUT"
    shift || true
    set +e
    "$OUT" "$@"
    RC=$?
    set -e
    rm -f "$OUT" "$OUT.o" 2>/dev/null || true
    exit $RC
}

cmd_add() {
    path=$1
    [ -n "$path" ] || die "usage: rmh add <path>"
    [ -d "$path" ] || die "not a directory: $path"
    mkdir -p deps
    base=$(basename "$path")
    dest="deps/$base"
    if [ -e "$dest" ]; then die "already vendored: $dest"; fi
    cp -a "$path" "$dest"
    echo "rmh: vendored $path -> $dest"
    if [ -f rmox.toml ] && ! grep -q '^\[deps\]' rmox.toml 2>/dev/null; then
        printf '\n[deps]\n' >> rmox.toml
    fi
    if [ -f rmox.toml ]; then
        echo "# $base = { path = \"$dest\" }" >> rmox.toml
    fi
}

cmd_info() {
    if [ ! -f rmox.toml ]; then
        echo "rmh: no rmox.toml in $(pwd)"
        exit 1
    fi
    echo "rmh: manifest $(pwd)/rmox.toml"
    echo "  name:    $(toml_get name || echo '?')"
    echo "  version: $(toml_get version || echo '?')"
    echo "  entry:   $(toml_get entry || echo '?')"
    N=$(toml_get native || true)
    [ -n "$N" ] && echo "  native:  $N"
    if [ -d deps ]; then
        echo "  deps/:"
        ls -1 deps 2>/dev/null | sed 's/^/    /' || echo "    (empty)"
    fi
}

cmd_check() {
    RMOXC=$(find_rmoxc)
    echo "rmh: rmoxc -> $RMOXC"
    $RMOXC --version 2>/dev/null || $RMOXC -v 2>/dev/null || true
    if [ -f rmox.toml ]; then
        ENTRY=$(toml_get entry || true)
        ENTRY=${ENTRY:-src/main.rmx}
        if [ -f "$ENTRY" ]; then
            echo "rmh: entry ok ($ENTRY)"
        else
            die "entry missing: $ENTRY"
        fi
    else
        echo "rmh: no rmox.toml (optional for check)"
    fi
    echo "rmh: check ok"
}

CMD=${1:-help}
case "$CMD" in
    init) shift; cmd_init "$@" ;;
    build) shift; cmd_build "$@" ;;
    run) shift; cmd_run "$@" ;;
    add) shift; cmd_add "$@" ;;
    info) cmd_info ;;
    check) cmd_check ;;
    version) echo "rmh 2.1" ;;
    help|-h|--help) usage ;;
    *) usage; exit 1 ;;
esac
