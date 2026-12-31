#!/usr/bin/env bash
# Capture only the IR actually sent to a compiler in this diagnostic build.
set -eu
package=${1:?expected PACKAGE OUT PREFIX SYMBOL...}
out=${2:?missing output directory}
prefix=${3:?missing runtime prefix}
shift 3
[[ "$prefix" =~ ^[a-z][a-z0-9_]*$ && $# -gt 0 ]] || exit 2
for symbol in "$@"; do
    [[ "$symbol" =~ ^[a-zA-Z_][a-zA-Z0-9_]*$ ]] || exit 2
done
# Resolve the real drivers before prepending our private shims to PATH.
driver=$(type -P clang || true)
versioned=$(type -P clang-18 || true)
if [[ -z "$driver$versioned" ]]; then
    echo 'Expected clang or clang-18 on PATH' >&2
    exit 2
fi
export ALPINE_CLANG=${driver:-$versioned} ALPINE_CLANG_18=${versioned:-$driver}
if [[ -z ${ALPINE_BLOOD_TARGET:-} && $OSTYPE == linux* && $HOSTTYPE == x86_64 ]]; then
    export ALPINE_BLOOD_TARGET=x86_64-unknown-linux-gnu
fi
tmp=$(mktemp -d "${TMPDIR:-/tmp}/callcheck.XXXXXXXX")
tmp=$(cd "$tmp" && pwd)
trap 'rm -rf -- "$tmp"' EXIT
# A fresh compiler DB alone can still reuse objects from the user's store.
export HOME="$tmp/home" XDG_CACHE_HOME="$tmp/cache" XDG_DATA_HOME="$tmp/data"
mkdir -m700 "$HOME" "$XDG_CACHE_HOME" "$XDG_DATA_HOME"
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
if [[ ${0##*/} == clang-18 ]]; then exec "$ALPINE_CLANG_18" "$@"; fi
exec "$ALPINE_CLANG" "$@"
CLANG
cp "$tmp/clang" "$tmp/clang-18"
chmod +x "$tmp/clang" "$tmp/clang-18"
PATH="$tmp:$PATH" BLOOD_RELEASE_CC=clang bash tools/blood.sh "$package" "$tmp" "$prefix"
for symbol in "$@"; do
    if ! test -s "$tmp/$symbol.ll"; then
        echo "Missing compiler input for $symbol. Check the Blood version and Clang backend." >&2
        exit 1
    fi
done
mkdir -p "$out"
cp "$tmp/$prefix.a" "$tmp/$prefix.h" "$tmp"/*.ll "$out/"
