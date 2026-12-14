# Security policy

## Supported versions

| Version | Supported |
|---------|-----------|
| 2.2.x   | Yes |
| 2.1.x   | Best effort |
| < 2.1   | No |

## Reporting a vulnerability

Do not open a public issue for exploitable security bugs in the compiler or generated binaries.

Prefer a private GitHub Security Advisory on this repository, or contact the maintainers directly.

Include:

- Affected version (`rmoxc -v`)
- Minimal reproduction
- Impact (crash, bad codegen, trust boundary)

## Scope notes

rMox is a systems language. Programs can call OS APIs and manage memory. Language-level unsafety alone is not a vulnerability unless the **compiler** miscompiles safe-looking code or the toolchain introduces unexpected privilege issues.
