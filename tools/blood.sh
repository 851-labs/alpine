#!/usr/bin/env bash
set -eu
out=$(mkdir -p "$2" && cd "$2" && pwd)
TMPDIR=$(mktemp -d "${TMPDIR:-/tmp}"/alpine.XXXXXXXX)
TMPDIR=$(cd "$TMPDIR" && pwd)
export TMPDIR
trap 'rm -rf -- "$TMPDIR"' EXIT
export BLOOD_CACHE_DIR="$TMPDIR/cache"
mkdir -m700 "$BLOOD_CACHE_DIR"
cd "$1"
if [[ ${4:-} == test ]]; then
    "${BLOOD:-blood}" test --db "$TMPDIR/db"
    exit
fi
prefix=${3:?supply a unique runtime prefix}
if [[ ! $prefix =~ ^[a-z][a-z0-9_]*$ ]]; then
    echo "Expected a lowercase C identifier for the runtime prefix" >&2
    exit 2
fi
set --
if [[ -n ${ALPINE_BLOOD_TARGET:-} ]]; then
    set -- --target "$ALPINE_BLOOD_TARGET"
fi
"${BLOOD:-blood}" build "$@" --rt-prefix "$prefix" --db "$TMPDIR/db" --release --emit staticlib \
    --emit-header "$TMPDIR/$prefix.h" -o "$TMPDIR/$prefix.a"
cp "$TMPDIR/$prefix."{a,h} "$out/"
