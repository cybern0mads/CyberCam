#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
res=${1:-1920x1080}
mode=${2:-video}
profile=${3:-standard}
case "$res" in 1440x1080|1640x1232|1920x1080|1280x960|960x720|1280x720|640x480) ;; *) echo 'Unsupported recording preset' >&2; exit 2;; esac
case "$mode" in video) args=(--record-seconds 10 --seconds 18); prefix=VIDEO;; lapse) args=(--lapse-seconds 20 --seconds 28 --interval-ms 500 --playback-fps 20); prefix=LAPSE;; *) echo 'Mode must be video or lapse' >&2; exit 2;; esac
case "$profile" in standard) extra=();; lowmem) export LIBCAMERA_RPI_CONFIG_FILE="$PWD/config/low-memory.yaml"; extra=(--camera-buffers 2);; *) echo 'Profile must be standard or lowmem' >&2; exit 2;; esac
mkdir -p "$HOME/Pictures"
out=$(mktemp -d "$HOME/Pictures/CyberCamNative-test.XXXXXX")
echo "TEST $res $mode $profile OUTPUT $out"
grep -i cma /proc/meminfo
./build/cybercam-native --size "$res" --fps 20 --output "$out" "${args[@]}" "${extra[@]}" 2>&1 | tee "$out/capture.log"
shopt -s nullglob
files=("$out"/CCN_${prefix}_*.mp4)
[[ ${#files[@]} == 1 ]] || { echo 'FAIL: expected exactly one completed MP4' >&2; exit 1; }
f=${files[0]}
ffprobe -v error -show_entries stream=codec_name,width,height,avg_frame_rate,nb_frames:format=duration,size -of default=noprint_wrappers=1 "$f"
actual=$(ffprobe -v error -select_streams v:0 -show_entries stream=width,height -of csv=p=0:s=x "$f")
[[ "$actual" == "$res" ]] || { echo "FAIL: requested $res but got $actual" >&2; exit 1; }
ffmpeg -v error -xerror -i "$f" -f null -
echo 'DECODE AND RESOLUTION PASSED'
grep -i cma /proc/meminfo
echo "Review capture timing and queue drops: $out/capture.log"
