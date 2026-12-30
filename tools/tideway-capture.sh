#!/usr/bin/env bash
exec bash "$(dirname "$0")/scene-capture.sh" "$1" tideway 115 "${2:-}"
