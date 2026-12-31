#!/usr/bin/env bash
# Observe a diagnostic build using the Clang backend. Run from the root.
set -eu
package=${1:?expected PACKAGE OUT PREFIX SYMBOL...}
out=${2:?missing output directory}
prefix=${3:?missing runtime prefix}
shift 3
[[ "$prefix" =~ ^[a-z][a-z0-9_]*$ && $# -gt 0 ]] || exit 2
for symbol in "$@"; do
    [[ "$symbol" =~ ^[a-zA-Z_][a-zA-Z0-9_]*$ ]] || exit 2
done
export ALPINE_CLANG=$(command -v clang)
test -x "$ALPINE_CLANG"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/callcheck.XXXXXXXX")
tmp=$(cd "$tmp" && pwd)
trap 'rm -rf -- "$tmp"' EXIT
export ALPINE_IR="$tmp" ALPINE_EXPORTS="$*"
cat > "$tmp/clang" <<'CLANG'
#!/bin/bash
set -eu
for src in "$@"; do
    if [[ $src = *.ll && -f "$src" ]]; then
        for symbol in $ALPINE_EXPORTS; do
            if grep -Eq "^define .*@${symbol}\\(" "$src"; then
                cp "$src" "$ALPINE_IR/$symbol.ll"
            fi
        done
    fi
done
exec "$ALPINE_CLANG" "$@"
CLANG
chmod +x "$tmp/clang"
PATH="$tmp:$PATH" BLOOD_RELEASE_CC=clang bash tools/blood.sh "$package" "$tmp" "$prefix"
for symbol in "$@"; do
    if ! test -s "$tmp/$symbol.ll"; then
        echo "Missing compiler input for $symbol. Check the Blood version and Clang backend." >&2
        exit 1
    fi
done
mkdir -p "$out"
cp "$tmp/$prefix.a" "$tmp/$prefix.h" "$tmp"/*.ll "$out/"
