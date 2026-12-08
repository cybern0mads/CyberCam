#!/bin/sh
set -eu
cd "$(dirname "$0")"
for tool in g++ cmake pkg-config ffmpeg; do
  command -v "$tool" >/dev/null || { echo "Missing $tool" >&2; exit 1; }
done
pkg-config --atleast-version=0.7.2 libcamera || { echo 'Need matching libcamera >= 0.7.2 development headers. Do not downgrade the device camera libraries.' >&2; exit 1; }
pkg-config --exists libavcodec libavformat libavutil || { echo "Need matching FFmpeg development headers" >&2; exit 1; }
pkg-config --exists alsa || { echo "Need libasound2-dev" >&2; exit 1; }
echo "Target: $(uname -m); libcamera $(pkg-config --modversion libcamera)"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCC_HOST_TESTS_ONLY=OFF
cmake --build build --parallel 1
ctest --test-dir build --output-on-failure
