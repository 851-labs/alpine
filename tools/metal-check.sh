#!/usr/bin/env bash
# Build only the native harness on an isolated Apple host. No game, window
# or Blood installation is required when using a staged archive and header.
set -eu
cd "$(dirname "$0")/.."
scene=${3:-pennant}
driver=$scene
backend=probe
flags=(-DALPINE_METAL)
case "$scene" in
    pennant) frames=(0 1) ;;
    runner) frames=(0 6 12 18) ;;
    stream) frames=(0 1 2); driver=runner; backend=stream; flags=(-DALPINE_METAL_STREAM) ;;
    ground) frames=(0 60 120 180); driver=runner; backend=stream
            flags=(-DALPINE_METAL_STREAM -DALPINE_RUNNER_LIGHT) ;;
    *) echo 'Expected pennant, runner, stream or ground' >&2; exit 2 ;;
esac
lib=${1:-build/$driver}
out=${2:-build/metal}
if [[ $(uname -s) != Darwin ]]; then
    cpu=$scene
    if [[ $scene == stream || $scene == ground ]]; then cpu=runner-$scene; fi
    echo "Metal validation requires macOS. Use make $cpu for the CPU check." >&2
    exit 2
fi
if ! xcode-select -p >/dev/null 2>&1; then
    echo "An existing Apple developer toolchain is required." >&2
    exit 2
fi
test -s "$lib/$driver.a" && test -s "$lib/$driver.h" || {
    echo "Expected the matching $driver.a and $driver.h in $lib" >&2
    exit 2
}
mkdir -p "$out"
TMPDIR=$(mktemp -d "${TMPDIR:-/tmp}/$scene.XXXXXXXX")
export TMPDIR
trap 'rm -rf -- "$TMPDIR"' EXIT
export CLANG_MODULE_CACHE_PATH="$TMPDIR/modules"
xcrun clang++ -arch arm64 -mmacosx-version-min=15.0 -std=c++17 -O2 -Wall -Wextra -fobjc-arc "${flags[@]}" \
    -I"$lib" "tests/$driver.cpp" "platform/metal/$backend.mm" "$lib/$driver.a" \
    -framework Foundation -framework Metal -o "$TMPDIR/probe"
if [[ $scene == stream || $scene == ground ]]; then
    "$TMPDIR/probe" "$TMPDIR" "--$scene"
else
    "$TMPDIR/probe" "$TMPDIR"
fi
for n in "${frames[@]}"; do
    test -s "$TMPDIR/$scene-$n.ppm"
done
for n in "${frames[@]}"; do
    mv "$TMPDIR/$scene-$n.ppm" "$out/$scene-$n.ppm"
done
echo "Checked frames in $out"
