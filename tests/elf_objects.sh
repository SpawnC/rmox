#!/usr/bin/env bash
# Check emitted ELF objects using an independent GNU binutils reader.
set -euo pipefail
export LC_ALL=C

root=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
cd "$root"

if ! command -v readelf >/dev/null 2>&1; then
    echo "GNU readelf is required (binutils)." >&2
    exit 1
fi
if [[ ! -x ./rmoxc ]]; then
    echo "Build rmoxc with make first." >&2
    exit 1
fi

work=$(mktemp -d)
trap 'rm -f "$work/x86_64.o" "$work/aarch64.o" "$work/report" "$work/errors"; rmdir "$work"' EXIT

require() {
    if ! grep -Eq "$1" "$work/report"; then
        echo "$target: missing $2" >&2
        cat "$work/report" >&2
        exit 1
    fi
}

for target in x86_64 aarch64; do
    ./rmoxc examples/e_func.rmx -target "$target" -c -o "$work/$target.o"
    if ! readelf -W -h -S -s -r "$work/$target.o" >"$work/report" 2>"$work/errors"; then
        cat "$work/errors" >&2
        exit 1
    fi
    if [[ -s "$work/errors" ]]; then
        cat "$work/errors" >&2
        exit 1
    fi

    require 'Class:[[:space:]]+ELF64$' 'ELF64 class'
    require 'Data:.*little endian$' 'little-endian data'
    require 'Type:[[:space:]]+REL[[:space:]]' 'relocatable type'
    require '[[:space:]]\.text[[:space:]]+PROGBITS[[:space:]]' '.text section'
    require '[[:space:]]\.rodata[[:space:]]+PROGBITS[[:space:]]' '.rodata section'
    require '[[:space:]]\.rela\.text[[:space:]]+RELA[[:space:]]' '.rela.text section'
    require '[[:space:]]\.symtab[[:space:]]+SYMTAB[[:space:]]' '.symtab section'
    require '[[:space:]]\.strtab[[:space:]]+STRTAB[[:space:]]' '.strtab section'
    for symbol in main add; do
        require "FUNC[[:space:]]+GLOBAL[[:space:]]+DEFAULT[[:space:]]+[0-9]+[[:space:]]+${symbol}$" "defined function $symbol"
    done
    for symbol in print print_int; do
        require "FUNC[[:space:]]+GLOBAL[[:space:]]+DEFAULT[[:space:]]+UND[[:space:]]+${symbol}$" "external function $symbol"
    done

    if [[ $target == x86_64 ]]; then
        require 'Machine:.*X86-64$' 'x86-64 machine'
        for symbol in add print print_int; do
            require "R_X86_64_PLT32[[:space:]]+[[:xdigit:]]+[[:space:]]+${symbol}[[:space:]]+-[[:space:]]+4$" "call relocation for $symbol"
        done
        require 'R_X86_64_PC32[[:space:]]+[[:xdigit:]]+[[:space:]]+\.Lstr_[0-9]+[[:space:]]+-[[:space:]]+4$' 'string address relocation'
    else
        require 'Machine:[[:space:]]+AArch64$' 'AArch64 machine'
        for symbol in add print print_int; do
            require "R_AARCH64_CALL26[[:space:]]+[[:xdigit:]]+[[:space:]]+${symbol}[[:space:]]+\+[[:space:]]+0$" "call relocation for $symbol"
        done
        require 'R_AARCH64_ADR_PREL_PG_HI21[[:space:]]+[[:xdigit:]]+[[:space:]]+\.Lstr_[0-9]+[[:space:]]+\+[[:space:]]+0$' 'string page relocation'
        require 'R_AARCH64_ADD_ABS_LO12_NC[[:space:]]+[[:xdigit:]]+[[:space:]]+\.Lstr_[0-9]+[[:space:]]+\+[[:space:]]+0$' 'string page-offset relocation'
    fi

    printf '%s: ELF object checks passed\n' "$target"
done
