#!/usr/bin/env bash
set -euo pipefail
out=$1
input=(-nostdin -loglevel error -threads 1 -f rawvideo -pix_fmt rgb24 -video_size 960x540 -framerate 30 -i -)
"$out/tideway" --frame 115 | ffmpeg "${input[@]}" -frames:v 1 -pix_fmt rgb24 -threads 1 -y "$out/tideway.png"
python3 "$(dirname "$0")/../tests/screenshots.py" "$out/tideway.png"
if [[ ${2:-} == --still ]]; then exit 0; fi
"$out/tideway" --frames | ffmpeg "${input[@]}" -an -c:v libx264 -threads 1 -crf 21 \
    -preset fast -pix_fmt yuv420p -movflags +faststart -y "$out/tideway.mp4"
