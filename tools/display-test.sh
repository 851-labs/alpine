#!/usr/bin/env bash
set -eu
TMPDIR=$(mktemp -d "${TMPDIR:-/tmp}"/orbit.XXXXXXXX)
TMPDIR=$(cd "$TMPDIR" && pwd)
export TMPDIR
trap 'rm -rf -- "$TMPDIR"' EXIT
xvfb-run -a -s "-extension GLX -screen 0 800x720x24" bash -eu -c '
    "${ORBIT_BINARY:-${OUT:-build}/orbit}" &
    pid=$!
    trap "kill $pid 2>/dev/null || true" EXIT
    id=$(timeout 5 xdotool search --sync --name "^Orbit$" | head -1)
    xdotool windowfocus "$id"
    sleep .2
    xwd -silent -id "$id" -out "$TMPDIR/start.xwd"
    xdotool key --delay 120 space
    xdotool keydown d
    sleep .33
    xdotool keyup d
    sleep .25
    xwd -silent -id "$id" -out "$TMPDIR/play.xwd"
    xdotool keydown Escape
    for i in {1..30}; do
        kill -0 "$pid" 2>/dev/null || break
        sleep .1
    done
    if kill -0 "$pid" 2>/dev/null; then exit 1; fi
    wait "$pid"
    trap - EXIT
'
if cmp -s "$TMPDIR/start.xwd" "$TMPDIR/play.xwd"; then exit 1; fi
if [[ -n ${1:-} ]]; then
    ffmpeg -loglevel error -threads 1 -i "$TMPDIR/start.xwd" -threads 1 -y "$1"
fi
