#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$ROOT"

count=0

for source in examples/*.rmx; do
    [[ -f "$source" ]] || continue

    output="$(./rmoxc "$source" -run)"
    status=$?

    printf 'PASS %s\n' "$source"
    count=$((count + 1))
done

if [[ "$count" -eq 0 ]]; then
    echo "No example programs found" >&2
    exit 1
fi

printf 'rMox smoke tests: %d passed\n' "$count"
