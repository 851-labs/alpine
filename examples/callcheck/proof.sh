#!/usr/bin/env bash
set -eu
dir=${1:?supply the diagnostic build directory}
compiler=${2:?supply Clang++}
# The fixture runs on Linux x86-64. Use an exact target string on both
# sides, including the vendor component. Do not normalize a mismatch.
flags=(--target=x86_64-unknown-linux-gnu -std=c++17 -fno-exceptions -O0 -Iinclude -I"$dir/exports")
"$compiler" "${flags[@]}" tests/parcel.cpp "$dir/exports/parcel_rt.a" -o "$dir/linked"
"$dir/linked"
"$compiler" "${flags[@]}" -S -emit-llvm tests/parcel.cpp -o "$dir/host.ll"
for symbol in alpine_parcel_rotate alpine_parcel_shift; do
    "$dir/llvm-layout" "$dir/exports/$symbol.ll" "$symbol" > "$dir/$symbol.blood.json"
    "$dir/llvm-layout" "$dir/host.ll" "$symbol" > "$dir/$symbol.host.json"
    "$dir/callcheck" "$dir/$symbol.blood.json" "$dir/$symbol.host.json"
done
"$compiler" "${flags[@]}" -S -emit-llvm examples/callcheck/wrong.cpp -o "$dir/wrong.ll"
"$dir/llvm-layout" "$dir/wrong.ll" alpine_parcel_rotate > "$dir/wrong.json"
status=0
"$dir/callcheck" "$dir/alpine_parcel_rotate.blood.json" "$dir/wrong.json" > "$dir/mismatch.json" || status=$?
test "$status" = 1
grep -Fq '"property":"count"' "$dir/mismatch.json"
grep -Fq '"path":"arg0.1"' "$dir/mismatch.json"
echo "PASS rejected the wrong slot count in a 48-byte return record"

# The same incorrect shape is invisible behind an opaque pointer. Demonstrate
# what still needs a separate header check. Neither control is linked.
symbol=alpine_parcel_shift
"$dir/llvm-layout" "$dir/wrong.ll" "$symbol" > "$dir/opaque.json"
"$dir/callcheck" "$dir/$symbol.blood.json" "$dir/opaque.json"
if "$compiler" "${flags[@]}" -DCHECK_POINTEE -fsyntax-only examples/callcheck/wrong.cpp 2>"$dir/pointee.log"; then
    echo "Wrong pointer layout passed the host checks" >&2
    exit 1
fi
grep -Fq 'wrong slot extent' "$dir/pointee.log"
grep -Fq 'wrong bins offset' "$dir/pointee.log"
echo "PASS opaque pointer required the independent slot extent and offset checks"
