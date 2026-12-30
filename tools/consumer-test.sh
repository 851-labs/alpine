#!/usr/bin/env bash
# Exercise two hosts sharing one source tree, using only their own build trees.
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
scratch=$(mktemp -d "${TMPDIR:-/tmp}/alpine-consumer.XXXXXXXX")
trap 'rm -rf -- "$scratch"' EXIT
scratch=$(cd "$scratch" && pwd)
export TMPDIR="$scratch/temp files"
mkdir "$TMPDIR"
cmake -G Ninja -S "$root" -B "$scratch/core" -DCMAKE_BUILD_TYPE=Release
cmake --build "$scratch/core" --parallel 1
ctest --test-dir "$scratch/core" --output-on-failure
cmake --install "$scratch/core" --prefix "$scratch/sdk"
mv "$scratch/sdk" "$scratch/moved sdk"
host() {
    local dest="$scratch/$1"
    shift
    cmake -G Ninja -S "$root/tests/consumer" -B "$dest" -DCMAKE_BUILD_TYPE=Release \
        -DWITH_BLOOD=ON "$@" || return 1
    cmake --build "$dest" --parallel 1 || return 1
    ctest --test-dir "$dest" --output-on-failure || return 1
    cmake --build "$dest" --parallel 1 > "$dest/second.log" || return 1
    grep -F 'no work to do' "$dest/second.log" || { cat "$dest/second.log"; return 1; }
}
host embedded -DCMAKE_CXX_COMPILER="${SECOND_CXX:-c++}" -DALPINE_SOURCE="$root" &
pid=$!
status=0
host installed -DCMAKE_PREFIX_PATH="$scratch/moved sdk" || status=1
wait "$pid" || status=1
rmdir "$TMPDIR"
exit "$status"
