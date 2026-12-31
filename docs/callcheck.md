# Compare lowered Blood and native calls

Run `make callcheck-test callcheck` on Linux x86-64 with Blood 0.0.25,
GNU Make 4.3+, Bash, Clang 18 and LLVM 18 development files. Use
`LLVM_CONFIG=llvm-config-18 CLANGXX=clang++-18` as needed. For the diagnostic
build, put the matching `clang` or `clang-18` on PATH. Use a distinct `OUT` for each job
and a private writable `TMPDIR` that allows executable files.

Callcheck exercises the [Parcel example](embedding.md#check-a-record-with-fixed-arrays)
through a real linked caller. It also compares the compiler inputs that
describe each side of those calls. The check reports the first differing
property and field path. It exits 1 on a mismatch. Keep the JSON files to
inspect all the fields.

The negative control uses a different declaration in its own translation
unit. Three eight-byte slots and four integers become two slots and six
integers. The 48-byte total stays unchanged. The probe **never links** the
incorrect translation unit. Expect a `count` mismatch at `arg0.1`, the
second field of the hidden return destination. A second control passes the
same wrong declaration by pointer. Its LLVM signature matches because the
pointer is opaque. The host must still check array extents and field
offsets against the generated header. The compile-only control demonstrates
both diagnostics without running the wrong declaration.

## Use your own exports

A host with both LLVM modules already available can start at the comparison
step. Both modules need the exact same target triple. The host module must
contain a real use of the symbol so that Clang emits its declaration.

### Capture a diagnostic library

Run from the Alpine checkout. Use an output directory distinct from the
shipping archive. For example, to collect two exports from one package,
run the following command.

```sh
bash examples/callcheck/capture.sh examples/parcel build/probe parcel_rt \
    alpine_parcel_rotate alpine_parcel_shift
```

The script uses a fresh HOME, XDG data and cache directories and a new
Blood database for each diagnostic build. This prevents a warm local store
from skipping the compiler. It intercepts both `clang` and `clang-18`
and forwards to the matching driver on PATH. On Linux x86-64 it defaults
to `ALPINE_BLOOD_TARGET=x86_64-unknown-linux-gnu`. An explicit target wins.
Use an absolute `BLOOD` path if your compiler lives under your usual HOME.

Run `make callcheck-capture-test` for the fast simulated driver regression.
To force a real recapture with Make, run `make -B callcheck-exports` before
`make callcheck`. An ordinary up-to-date Make target reuses its outputs.
It produces `parcel_rt.a`, `parcel_rt.h` and one `SYMBOL.ll` per requested
export. Use plain C identifiers. A module may contain other functions,
constants and paths. Keep the entire diagnostic directory private.
A missing compiler input fails the command. Ignore outputs on any failure.
The normal library build does not use this adapter.

Blood 0.0.25's standalone `--emit ir` for this example rooted the executable
and omitted the library entries. The capture depends on the current static
library backend invoking Clang with LLVM files. This is an interim bridge
while compiler-native export metadata is unavailable.

### Compare a declaration and definition

```sh
make callcheck-build build/callcheck/llvm-layout
clang++ --target=x86_64-unknown-linux-gnu -std=c++17 -O0 -S -emit-llvm \
    -Iinclude -Ibuild/probe tests/parcel.cpp -o build/probe/host.ll

cd build/probe
symbol=alpine_parcel_rotate
../callcheck/llvm-layout "$symbol.ll" "$symbol" > blood.json
../callcheck/llvm-layout host.ll "$symbol" > host.json
../callcheck/callcheck blood.json host.json
```

For a real host, preserve its target, headers, defines, packing and ABI
options. Never edit a triple to make the comparison pass. Run each step
only after the previous one succeeds. `llvm-layout` exits 2 for a missing
function, unreadable module or unsupported shape. It uses the LLVM library
to read a trusted compiler artifact without executing it. Pass only its
complete output to Callcheck.

## Reading version 1

The optional [LLVM adapter](../examples/callcheck/llvm.cpp) emits one JSON
object per symbol. [Blood](../examples/callcheck/main.blood) checks the
version, symbol, target, calling convention and ordered field descriptions.
An empty description fails.

- `return` describes the LLVM return. `arg0`, `arg1` and so on include
  hidden parameters. `direct` describes a direct LLVM operand. `sret` and
  `byval` describe the record behind an indirect return or copied argument.
  `required` is explicit parameter alignment in bytes, zero when absent.
- `.0`, `.1` and so on are zero-based field indexes. `[]` describes the
  first array element. Compare its shape once, along with the array's
  count and stride. Generated record names do not affect this comparison.
- Offsets are relative to the top-level operand or indirect record. Sizes,
  offsets, alignments and strides are in bytes. Scalar widths are in bits.
  The example yields a 48-byte record, slots starting at byte 8 with stride
  8 and integers starting at byte 32 with stride 4.
- On this target, the rotate export lowers to a void return, an aligned
  `sret` destination and a `byval` input. The shift export has a void return
  and one opaque pointer. An opaque pointer carries no pointee layout.
  Retain the header assertions and runtime exercise for that case.

This diagnostic covers the observed non-variadic C calls with plain structs,
fixed arrays, scalars and default-address-space pointers. It compares ABI
shape, including sign and zero extension where specified. It cannot infer
source field names, ownership, signedness of a plain LLVM integer, machine
register assignments or all target-specific attributes. It cannot prove
compatibility of a different compiler build. The linked test and target
hardware checks remain necessary. LLVM is only a diagnostic dependency.
