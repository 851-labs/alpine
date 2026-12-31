#!/usr/bin/env bash
# Build only the native harness on an isolated Apple host. No game, window
# or Blood installation is required when using a staged archive and header.
set -eu
cd "$(dirname "$0")/.."
scene=${3:-pennant}
case "$scene" in
    pennant) frames=(0 1) ;;
    runner) frames=(0 6 12 18) ;;
    *) echo 'Expected pennant or runner' >&2; exit 2 ;;
esac
lib=${1:-build/$scene}
out=${2:-build/metal}
if [[ $(uname -s) != Darwin ]]; then
    echo "Metal validation requires macOS. Use make $scene for the CPU check." >&2
    exit 2
fi
if ! xcode-select -p >/dev/null 2>&1; then
    echo "An existing Apple developer toolchain is required." >&2
    exit 2
fi
test -s "$lib/$scene.a" && test -s "$lib/$scene.h" || {
    echo "Expected the matching $scene.a and $scene.h in $lib" >&2
    exit 2
}
mkdir -p "$out"
TMPDIR=$(mktemp -d "${TMPDIR:-/tmp}/$scene.XXXXXXXX")
export TMPDIR
trap 'rm -rf -- "$TMPDIR"' EXIT
export CLANG_MODULE_CACHE_PATH="$TMPDIR/modules"
xcrun clang++ -arch arm64 -mmacosx-version-min=15.0 -std=c++17 -O2 -Wall -Wextra -fobjc-arc -DALPINE_METAL \
    -I"$lib" "tests/$scene.cpp" platform/metal/probe.mm "$lib/$scene.a" \
    -framework Foundation -framework Metal -o "$TMPDIR/probe"
"$TMPDIR/probe" "$TMPDIR"
for n in "${frames[@]}"; do
    test -s "$TMPDIR/$scene-$n.ppm"
done
for n in "${frames[@]}"; do
    mv "$TMPDIR/$scene-$n.ppm" "$out/$scene-$n.ppm"
done
echo "Checked frames in $out"
