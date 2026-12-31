#!/usr/bin/env bash
set -eu
if ! [[ -t 0 && -t 1 ]]; then
    echo 'Use an interactive truecolor terminal or run make lantern for the replay.' >&2
    exit 2
fi
read -r rows columns < <(stty size)
width=64
if (( rows >= 38 && columns >= 129 )); then width=128
elif (( rows >= 29 && columns >= 97 )); then width=96
elif (( rows < 20 || columns < 65 )); then
    echo 'Please enlarge the terminal to at least 65 columns and 20 rows.' >&2
    exit 2
fi
mode=$(stty -g)
trap 'stty "$mode"; printf "\033[0m\033[?25h\033[?1049l"' EXIT
printf '\033[?1049h\033[?25l'
stty -echo -icanon min 1 time 0
"$1" play "$2" "$width"
