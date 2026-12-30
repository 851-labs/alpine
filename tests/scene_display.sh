#!/usr/bin/env bash
# Drive the keyboard path and compare the final X11 replay to the headless render.
set -eu
TMPDIR=$(mktemp -d "${TMPDIR:-/tmp}/tideway.XXXXXXXX")
export TMPDIR
trap 'rm -rf -- "$TMPDIR"' EXIT
"$1" --frame "${3:-392}" > "$TMPDIR/finish.rgb"
xvfb-run -a -s "-extension GLX -screen 0 1024x600x24" bash -eu -c '
    "$1" &
    pid=$!
    trap "kill $pid 2>/dev/null || true" EXIT
    id=$(timeout 5 xdotool search --sync --name "^${2}$" | head -1)
    xdotool windowfocus "$id"
    sleep .3
    xwd -silent -id "$id" -out "$TMPDIR/start.xwd"
    xdotool keydown w keydown e
    sleep .35
    xdotool keyup e key --delay 90 space
    sleep .25
    xdotool keyup w
    xwd -silent -id "$id" -out "$TMPDIR/drive.xwd"
    if cmp -s "$TMPDIR/start.xwd" "$TMPDIR/drive.xwd"; then exit 1; fi
    xdotool key --delay 160 r
    sleep "$3"
    for i in {1..12}; do
        xwd -silent -id "$id" -out "$TMPDIR/window.xwd"
        ffmpeg -nostdin -v error -threads 1 -i "$TMPDIR/window.xwd" -pix_fmt rgb24 \
            -threads 1 -f rawvideo -y "$TMPDIR/window.rgb"
        if cmp -s "$TMPDIR/window.rgb" "$TMPDIR/finish.rgb"; then break; fi
        sleep .25
    done
    cmp "$TMPDIR/window.rgb" "$TMPDIR/finish.rgb"
    xdotool keydown Escape
    for i in {1..30}; do
        kill -0 "$pid" 2>/dev/null || break
        sleep .1
    done
    if kill -0 "$pid" 2>/dev/null; then exit 1; fi
    wait "$pid"
    trap - EXIT
' bash "$1" "${2:-Tideway}" "${4:-6.6}"
echo "PASS keyboard input and pixel-identical headless / X11 finish"
