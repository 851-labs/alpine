#!/usr/bin/env bash
set -eu
out=$(mkdir -p "$2" && cd "$2" && pwd)
TMPDIR=$(mktemp -d /tmp/alpine.XXXXXXXX)
export TMPDIR
trap 'rm -rf -- "$TMPDIR"' EXIT
export BLOOD_CACHE_DIR="$TMPDIR/cache"
mkdir -m700 "$BLOOD_CACHE_DIR"
cd "$1"
if [[ ${4:-} == test ]]; then
    blood test --db "$TMPDIR/db"
    exit
fi
blood build --rt-prefix "${3:?supply a unique runtime prefix}" --db "$TMPDIR/db" --release --emit staticlib --emit-header "$TMPDIR/rules.h" -o "$TMPDIR/rules.a"
cp "$TMPDIR"/rules.{a,h} "$out/"
