#!/usr/bin/env bash
set -eu
mode=orbit
frame=start
binary=${OUT:-build}/orbit
if [[ ${1:-} == --relay ]]; then
    shift
    mode=relay
    frame=play
    binary=${OUT:-build}/relay/relay_play
fi
export ORBIT_BINARY="${ORBIT_BINARY:-$binary}"
TMPDIR=$(mktemp -d "${TMPDIR:-/tmp}"/orbit.XXXXXXXX)
TMPDIR=$(cd "$TMPDIR" && pwd)
export TMPDIR
trap 'rm -rf -- "$TMPDIR"' EXIT
xvfb-run -a -s "-extension GLX -screen 0 800x720x24" bash -eu -c '
    "$ORBIT_BINARY" &
    pid=$!
    trap "kill $pid 2>/dev/null || true" EXIT
    id=$(timeout 5 xdotool search --sync --name "^Orbit$" | head -1)
    xdotool windowfocus "$id"
    sleep .2
    xwd -silent -id "$id" -out "$TMPDIR/start.xwd"
    if [[ $1 == relay ]]; then
        # Watch the recorded run through the third catch, before cashing in.
        xdotool key --delay 90 r
        sleep 5.12
    else
        xdotool key --delay 120 space
        xdotool keydown d
        sleep .33
        xdotool keyup d
        sleep .25
    fi
    xwd -silent -id "$id" -out "$TMPDIR/play.xwd"
    xdotool keydown Escape
    for i in {1..30}; do
        kill -0 "$pid" 2>/dev/null || break
        sleep .1
    done
    if kill -0 "$pid" 2>/dev/null; then exit 1; fi
    wait "$pid"
    trap - EXIT
' bash "$mode"
if cmp -s "$TMPDIR/start.xwd" "$TMPDIR/play.xwd"; then exit 1; fi
# XWD stores 24-bit X11 pixels in 32 bits. The padding byte is not alpha.
png="$TMPDIR/$mode.png"
ffmpeg -nostdin -loglevel error -threads 1 -i "$TMPDIR/$frame.xwd" \
    -frames:v 1 -pix_fmt rgb24 -threads 1 "$png"
python3 "$(dirname "$0")/../tests/screenshots.py" "$png"
if [[ -n ${1:-} ]]; then
    cp "$png" "$1"
fi
