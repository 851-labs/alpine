#!/usr/bin/env bash
# Exercise compiler driver selection and store lifetime without a real compiler.
set -eu
probe=${1:-examples/callcheck/capture.sh}
root=$(mktemp -d "${TMPDIR:-/tmp}/drivers.XXXXXXXX")
root=$(cd "$root" && pwd)
trap 'rm -rf -- "$root"' EXIT
export TMPDIR="$root/tmp" HOME="$root/home" ALPINE_TEST_ROOT="$root"
mkdir -p "$TMPDIR" "$HOME" "$root/bin"
export PATH="$root/bin:$PATH" BLOOD="$root/bin/blood"
cat > "$BLOOD" <<'DRIVER'
#!/usr/bin/env bash
set -eu
[[ $1 == build ]]
while (($#)); do
    case $1 in
        --target) target=$2; shift ;;
        --emit-header) header=$2; shift ;;
        -o) archive=$2; shift ;;
    esac
    shift
done
printf 'library\n' > "$archive"
printf 'header\n' > "$header"
if [[ -e "$HOME/compiled" ]]; then exit 0; fi
printf '%s\n' "$HOME" >> "$ALPINE_TEST_ROOT/stores"
touch "$HOME/compiled"
printf 'target triple = "%s"\ndefine void @example() { ret void }\n' "${target:-}" > "$TMPDIR/module.ll"
"$TEST_DRIVER" "$TMPDIR/module.ll"
DRIVER
for name in clang clang-18; do
    printf '%s\n' '#!/usr/bin/env bash' 'echo "${0##*/}" >> "$ALPINE_TEST_ROOT/drivers"' >"$root/bin/$name"
done
chmod +x "$root/bin/"*
capture() { bash "$probe" examples/parcel "$root/out" sample_rt "$1"; }
export ALPINE_BLOOD_TARGET=x86_64-unknown-linux-gnu
for TEST_DRIVER in clang-18 clang clang-18; do
    export TEST_DRIVER
    capture example
    grep -q 'x86_64-unknown-linux-gnu' "$root/out/example.ll"
done
test "$(sort -u "$root/stores" | wc -l)" -eq 3
printf 'clang-18\nclang\nclang-18\n' | cmp - "$root/drivers"
test ! -e "$HOME/compiled"
# A successful compiler exit without the requested definition must still fail.
cp "$root/out/example.ll" "$root/previous"
if capture absent 2>"$root/error"; then exit 1; fi
grep -q 'Missing compiler input for absent' "$root/error"
cmp "$root/out/example.ll" "$root/previous"
test -z "$(ls -A "$TMPDIR")"
echo "PASS fresh stores, versioned drivers, explicit target and missing export"
