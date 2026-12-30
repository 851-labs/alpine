#!/usr/bin/env bash
set -euo pipefail
out=$1
name=$2
tick=$3
input=(-nostdin -loglevel error -threads 1 -f rawvideo -pix_fmt rgb24 -video_size 960x540 -framerate 30 -i -)
"$out/$name" --frame "$tick" | ffmpeg "${input[@]}" -frames:v 1 -pix_fmt rgb24 -threads 1 -y "$out/$name.png"
python3 "$(dirname "$0")/../tests/screenshots.py" "$out/$name.png"
if [[ ${4:-} == --still ]]; then exit 0; fi
"$out/$name" --frames | ffmpeg "${input[@]}" -an -c:v libx264 -threads 1 -crf 21 \
    -preset fast -pix_fmt yuv420p -movflags +faststart -y "$out/$name.mp4"
