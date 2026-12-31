#!/usr/bin/env bash
set -eu
tool=$1
builder=$2
d=$(mktemp -d "${TMPDIR:-/tmp}/lantern.XXXXXXXX")
trap 'rm -rf "$d"' EXIT
cp examples/lantern/parts/*.json "$d/"
house=$d/house.json
bake() {
    "$builder" -s --no-print-directory lantern="$tool" lantern_inputs="$d" lantern_dir="$d" lantern-bake
}
save() {
    for f in "$d"/*.kit; do
        cp -p "$f" "$f.saved"
        ls -i "$f" > "$f.id"
    done
    cp "$house" "$d/saved.json"
    "$tool" check "$house" > "$d/saved.txt"
}
# Verify all unrelated compiled layers retain contents, identity and timestamp.
edit() {
    local id=$1 pattern=$2 tick=$3 extra=${4:-}
    save
    "$tool" frame "$house" "$tick" 320 "$d/before.ppm"
    sed "$pattern" "examples/lantern/parts/$id.part.json" > "$d/$id.part.json"
    touch -r "$d/$id.kit" "$d/$id.part.json"
    bake
    for name in roof shell entry snow finishes window; do
        f=$d/$name.kit
        if [[ $name == "$id" || $name == "$extra" ]]; then
            if cmp -s "$f" "$f.saved"; then echo "$name stayed stale"; exit 1; fi
        else
            cmp "$f" "$f.saved"
            ls -i "$f" | cmp - "$f.id"
            test ! "$f" -nt "$f.saved"
        fi
    done
    "$tool" frame "$house" "$tick" 320 "$d/after.ppm"
    if cmp -s "$d/before.ppm" "$d/after.ppm"; then echo "$id edit invisible at $tick"; exit 1; fi
    "$tool" check "$house" > "$d/current.txt"
    echo "$id changed in play at tick $tick"
}

bake
"$tool" bake "$d/reversed.json" "$d"/{finishes,entry,window,shell,snow,roof}.kit
cmp "$house" "$d/reversed.json"
"$tool" check "$house" | grep -F '"stop_mm":570' | grep -F '"lit":true'
"$tool" walk "$house" f | grep -F '"lit":false'
"$tool" walk "$house" "$(printf 'w%.0s' {1..60})" | grep -E '"contacts":[1-9]'
edit window 's/330/480/' 34
grep -F '"sill_face_mm":480,"stop_mm":720' "$d/current.txt"
edit roof 's/216/264/' 0 snow
old=$(sed -E 's/.*"roof_mm":([0-9]+).*/\1/' "$d/saved.txt")
new=$(sed -E 's/.*"roof_mm":([0-9]+).*/\1/' "$d/current.txt")
test "$new" -gt "$old"
edit finishes 's/"x": 32, "y": 153, "z": 150/"x": 184, "y": 56, "z": 49/' 24
cmp "$d/saved.txt" "$d/current.txt"
edit entry 's/1160/420/' 121
grep -F '"path_open":false' "$d/current.txt" | grep -F '"lit":false'
save
sed 's/"offset_mm": 0/"offset_mm": 1/' examples/lantern/parts/shell.part.json > "$d/shell.part.json"
if bake 2>"$d/error"; then exit 1; fi
grep 'brace.left.*gap' "$d/error"
cmp "$house" "$d/saved.json"
"$tool" check "$house" | cmp - "$d/saved.txt"
