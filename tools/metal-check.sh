#!/usr/bin/env bash
# Build only the native harness on an isolated Apple host. No game, window
# or Blood installation is required when using a staged archive and header.
set -eu
cd "$(dirname "$0")/.."
lib=${1:-build/pennant}
out=${2:-build/metal}
if [[ $(uname -s) != Darwin ]]; then
    echo "Metal validation requires macOS. Use make pennant for the CPU check." >&2
    exit 2
fi
if ! xcode-select -p >/dev/null 2>&1; then
    echo "An existing Apple developer toolchain is required." >&2
    exit 2
fi
test -s "$lib/pennant.a" && test -s "$lib/pennant.h" || {
    echo "Expected the matching pennant.a and pennant.h in $lib" >&2
    exit 2
}
mkdir -p "$out"
TMPDIR=$(mktemp -d "${TMPDIR:-/tmp}/pennant.XXXXXXXX")
export TMPDIR
trap 'rm -rf -- "$TMPDIR"' EXIT
export CLANG_MODULE_CACHE_PATH="$TMPDIR/modules"
xcrun clang++ -arch arm64 -mmacosx-version-min=15.0 -std=c++17 -O2 -Wall -Wextra -fobjc-arc -DALPINE_METAL \
    -I"$lib" tests/pennant.cpp platform/metal/probe.mm "$lib/pennant.a" \
    -framework Foundation -framework Metal -o "$TMPDIR/probe"
"$TMPDIR/probe" "$TMPDIR"
for n in 0 1; do
    mv "$TMPDIR/pennant-$n.ppm" "$out/pennant-$n.ppm"
done
echo "Checked frames in $out"
