"""Check the actual PNG format and pixels, including alpha after decoding."""

import struct
import subprocess
import sys
from pathlib import Path


def check(path):
    with path.open("rb") as file:
        header = file.read(26)
    if len(header) != 26 or header[:8] != b"\x89PNG\r\n\x1a\n" or header[12:16] != b"IHDR":
        raise ValueError("missing PNG header")
    width, height, depth, color = struct.unpack(">IIBB", header[16:])
    expected = (760, 680) if path.stem in ("orbit", "relay") else (960, 540)
    if path.stem in ("beacon", "piper"):
        expected = (720, 640)
    if path.stem == "section":
        expected = (1280, 512)
    if path.stem == "crosswind":
        expected = (800, 450)
    if (width, height) != expected:
        raise ValueError(f"expected {expected}, got {width}x{height}")
    # Decode to RGBA so even a color-key transparency chunk gets checked.
    pixels = subprocess.check_output([
        "ffmpeg", "-nostdin", "-v", "error", "-xerror", "-threads", "1",
        "-i", str(path), "-frames:v", "1", "-pix_fmt", "rgba",
        "-threads", "1", "-f", "rawvideo", "-"
    ])
    if len(pixels) != width * height * 4:
        raise ValueError("incomplete decoded frame")
    opaque = pixels[3::4].count(255)
    if opaque != width * height:
        raise ValueError(f"only {opaque}/{width * height} pixels opaque")
    if (depth, color) != (8, 2):
        raise ValueError(f"expected RGB24, got depth {depth}, PNG color type {color}")
    if pixels == pixels[:4] * (width * height):
        raise ValueError("solid-color frame")
    print(f"PASS {path.name}  {width}x{height} RGB24  {opaque} opaque pixels")


if __name__ == "__main__":
    failed = False
    for name in sys.argv[1:] or ["docs/orbit.png", "docs/relay.png", "docs/tideway.png", "docs/skyferry.png", "docs/beacon.png", "docs/crosswind.png", "docs/piper.png", "docs/section.png"]:
        try:
            check(Path(name))
        except (ValueError, OSError, subprocess.CalledProcessError) as error:
            print(f"FAIL {name}: {error}", file=sys.stderr)
            failed = True
    sys.exit(int(failed))
