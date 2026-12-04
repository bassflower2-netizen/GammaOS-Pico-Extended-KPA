#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
out=${1:?output directory}; mode=${2:?host or arm-linux or flat}
compiler=${CC:-gcc}; arch=(); runner=()
case "$mode" in
  host) ;;
  arm-linux|flat) compiler=arm-linux-gnueabi-gcc; arch=(-marm -march=armv7-a -mfloat-abi=soft -static); runner=(qemu-arm) ;;
  *) exit 2 ;;
esac
mkdir -p "$out"
python3 cores/pcsx-rearmed-pico/pacer_test.py "$out/ps1-pacer-test.c"
"$compiler" "${arch[@]}" -std=gnu99 -O2 -Wall -Wextra -Werror \
  "$out/ps1-pacer-test.c" -o "$out/ps1-pacer-test"
timeout 30 "${runner[@]}" "$out/ps1-pacer-test"
"$compiler" "${arch[@]}" -std=gnu99 -O2 -Wall -Wextra -Werror \
  cores/pcsx-rearmed-pico/video_test.c emu/ps1/ps1_video.c -o "$out/ps1-video-test"
timeout 30 "${runner[@]}" "$out/ps1-video-test"
"$compiler" "${arch[@]}" -std=gnu99 -O2 -Wall -Wextra -Werror -pthread \
  -Icores/pcsx-rearmed-pico/test_headers cores/pcsx-rearmed-pico/worker_test.c \
  cores/pcsx-rearmed-pico/worker_posix.c emu/ps1/ps1_worker.c -o "$out/ps1-worker-test"
for scenario in normal stack create resume; do
  timeout 30 "${runner[@]}" "$out/ps1-worker-test" "$scenario"
done
