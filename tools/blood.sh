#!/usr/bin/env bash
set -eu
out=$(mkdir -p "$2" && cd "$2" && pwd)
TMPDIR=$(mktemp -d "${TMPDIR:-/tmp}"/alpine.XXXXXXXX)
TMPDIR=$(cd "$TMPDIR" && pwd)
export TMPDIR
trap 'rm -rf -- "$TMPDIR"' EXIT
export BLOOD_CACHE_DIR="$TMPDIR/cache"
mkdir -m700 "$BLOOD_CACHE_DIR"
entry=()
if [[ ( ${4:-} == exe || ${4:-} == wasm || ${4:-} == standalone || ${4:-} == test ) && -n ${5:-} ]]; then
    # Keep only the flat app and its explicitly selected local packages in scope.
    mkdir -p "$TMPDIR/project/app"
    cp "$1"/*.blood "$TMPDIR/project/app/"
    index=0
    for package in "${@:5}"; do
        member="$TMPDIR/project/packages/$index"
        mkdir -p "$member"
        cp "$package"/*.blood "$member/"
        index=$((index+1))
    done
    cd "$TMPDIR/project"
    echo 'Workspace { members: ["app","packages/*"] }' >workspace.blood
    entry=("$3.main")
else
    cd "$1"
fi
if [[ ${4:-} == test ]]; then
    "${BLOOD:-blood}" test --db "$TMPDIR/db"
    exit
fi
if [[ ${4:-} == wasm ]]; then
    "${BLOOD:-blood}" build "${entry[@]}" --db "$TMPDIR/db" --dev \
        --target wasm32-unknown-unknown --emit cdylib -o "$TMPDIR/module.wasm"
    stage=$(mktemp "$out/.module.XXXXXXXX")
    trap 'rm -rf -- "$TMPDIR"; rm -f -- "$stage"' EXIT
    cp "$TMPDIR/module.wasm" "$stage"
    mv -f "$stage" "$out/$3.wasm"
    exit
fi
if [[ ${4:-} == exe ]]; then
    "${BLOOD:-blood}" build "${entry[@]}" --db "$TMPDIR/db" --release -o "$TMPDIR/program"
    stage=$(mktemp "$out/.program.XXXXXXXX")
    trap 'rm -rf -- "$TMPDIR"; rm -f -- "$stage"' EXIT
    cp "$TMPDIR/program" "$stage"
    chmod u+x "$stage"
    mv -f "$stage" "$out/$3"
    exit
fi
prefix=${3:?supply a unique runtime prefix}
if [[ ! $prefix =~ ^[a-z][a-z0-9_]*$ ]]; then
    echo "Expected a lowercase C identifier for the runtime prefix" >&2
    exit 2
fi
# An isolated executable with a single Blood runtime can skip symbol
# prefixing and its target-specific relocatable link step.
if [[ ${4:-} == standalone ]]; then
    set -- "${entry[@]}"
else
    set -- --rt-prefix "$prefix"
fi
if [[ -n ${ALPINE_BLOOD_TARGET:-} ]]; then
    set -- "$@" --target "$ALPINE_BLOOD_TARGET"
fi
"${BLOOD:-blood}" build "$@" --db "$TMPDIR/db" --release --emit staticlib \
    --emit-header "$TMPDIR/$prefix.h" -o "$TMPDIR/$prefix.a"
cp "$TMPDIR/$prefix."{a,h} "$out/"
