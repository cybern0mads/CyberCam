#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
size=${1:-1640x1232}
if (($#)); then shift; fi
looks=("$@")
if ((${#looks[@]}==0)); then looks=(NORMAL GREEN CYBERVISION FILM1999 VIRTUALRED); fi
mkdir -p "$HOME/Pictures"
root=$(mktemp -d "$HOME/Pictures/CyberCamNative-filter-test.XXXXXX")
for look in "${looks[@]}"; do
    dir="$root/$look"; mkdir -p "$dir"
    ./run-ssh.sh --size "$size" --fps 20 --seconds 15 --record-seconds 10 --filter "$look" --output "$dir" 2>&1 | tee "$dir/capture.log"
    f=$(find "$dir" -maxdepth 1 -type f -name 'CCN_VIDEO_*.mp4' -print -quit)
    [[ -n "$f" ]] || { echo "No recording for $look"; exit 1; }
    ffprobe -v error -show_entries stream=width,height,avg_frame_rate,nb_frames:format=duration -of default=noprint_wrappers=1 "$f"
    ffmpeg -v error -xerror -i "$f" -f null -
    echo "DECODE PASSED $look"
    grep -E 'PROFILE |MP4_SAVED' "$dir/capture.log"
done
echo "Logs: $root"
