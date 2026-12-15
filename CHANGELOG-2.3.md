# rMox 2.3

## Native parity
- Expanded `rmox_rt.c`: `print_float`, `input`, `abs`, `clamp`, `sign`
- Documented runtime symbols and link rules in `docs/NATIVE.md`
- Architecture notes for the `-native` pipeline

## Docs
- Language guide version → 2.3
- README release table and doc links

## Notes
Default backend remains IR → NASM → ld. `-native` stays optional.
