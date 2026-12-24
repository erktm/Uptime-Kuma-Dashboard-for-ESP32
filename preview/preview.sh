#!/usr/bin/env bash
# Builds the interface for your computer, runs the tests and saves screenshots in preview/images/.
# "./preview/preview.sh live https://uptime.example.com rack" renders live.png with the current
# data of that status page.
set -euo pipefail
cd "$(dirname "$0")/.."
libs="$(arduino-cli config get directories.user)/libraries"
build="${TMPDIR:-/tmp}/rack-monitor-preview"
mkdir -p "$build/o" preview/images
flags=(-O1 -w -I "$libs/lvgl" -I "$libs/lvgl/src" -I "$libs/lvgl/include" -I "$libs/ArduinoJson/src" -I rack-monitor
       "-DLV_CONF_PATH=\"$PWD/rack-monitor/lv_conf.h\"")

# LVGL does not change, so compile it only once
if [[ ! -f "$build/lvgl.a" || rack-monitor/lv_conf.h -nt "$build/lvgl.a" ]]; then
  export build
  (cd "$libs/lvgl/src" && find . -name '*.c' -print0) |
    (cd "$libs/lvgl/src" && xargs -0 -P 8 -n 8 bash -c '
      flags=("${@:1:$0}"); shift "$0"
      for f in "$@"; do clang "${flags[@]}" -c "$f" -o "$build/o/$(echo "${f#./}" | tr / _).o" || exit 255; done
    ' "${#flags[@]}" "${flags[@]}")
  ar rcs "$build/lvgl.a" "$build"/o/*.o
fi
clang "${flags[@]}" -c rack-monitor/font_medium.c -o "$build/font_medium.o" &
clang "${flags[@]}" -c rack-monitor/font_bold.c -o "$build/font_bold.o" &
clang "${flags[@]}" -c rack-monitor/lvgl_psram.c -o "$build/lvgl_psram.o" &
wait
clang++ -std=c++17 "${flags[@]}" preview/main.cpp rack-monitor/{ui,kuma,config}.cpp "$build"/{font_medium,font_bold,lvgl_psram}.o "$build/lvgl.a" -o "$build/preview"
rm -f "$build"/*.ppm
if [[ "${1:-}" == live ]]; then
  api="${2:?URL of Uptime Kuma is missing}/api/status-page"
  slug="${3:?slug of the status page is missing}"
  curl -fsS -m 10 "$api/$slug" -o "$build/status-page.json"
  curl -fsS -m 10 "$api/heartbeat/$slug" -o "$build/heartbeats.json"
  "$build/preview" "$build" "$build/status-page.json" "$build/heartbeats.json"
else
  "$build/preview" "$build"
fi
python3 -I - "$build" preview/images <<'P'
import glob, os, struct, sys, zlib
for path in sorted(glob.glob(sys.argv[1] + "/*.ppm")):
    header, _, _, data = open(path, "rb").read().split(b"\n", 3)
    rows = b"".join(b"\0" + data[y * 1440:(y + 1) * 1440] for y in range(320))
    chunk = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    name = os.path.basename(path)[:-4] + ".png"
    open(os.path.join(sys.argv[2], name), "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 480, 320, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b""))
P
