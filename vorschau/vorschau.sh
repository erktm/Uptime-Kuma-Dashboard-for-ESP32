#!/usr/bin/env bash
# Baut die Oberflaeche fuer den Mac, prueft die Auswertung und schreibt Bilder nach vorschau/bilder/.
# Mit "./vorschau/vorschau.sh live https://uptime.example.com rack" zeigt live.png den aktuellen
# Stand dieser Statusseite.
set -euo pipefail
cd "$(dirname "$0")/.."
libs="$(arduino-cli config get directories.user)/libraries"
bau="${TMPDIR:-/tmp}/rack-monitor-vorschau"
mkdir -p "$bau/o" vorschau/bilder
flags=(-O1 -w -I "$libs/lvgl" -I "$libs/lvgl/src" -I "$libs/lvgl/include" -I "$libs/ArduinoJson/src" -I rack-monitor
       "-DLV_CONF_PATH=\"$PWD/rack-monitor/lv_conf.h\"")

# LVGL aendert sich nicht: nur beim ersten Mal uebersetzen
if [[ ! -f "$bau/lvgl.a" || rack-monitor/lv_conf.h -nt "$bau/lvgl.a" ]]; then
  export bau
  (cd "$libs/lvgl/src" && find . -name '*.c' -print0) |
    (cd "$libs/lvgl/src" && xargs -0 -P 8 -n 8 bash -c '
      flags=("${@:1:$0}"); shift "$0"
      for f in "$@"; do clang "${flags[@]}" -c "$f" -o "$bau/o/$(echo "${f#./}" | tr / _).o" || exit 255; done
    ' "${#flags[@]}" "${flags[@]}")
  ar rcs "$bau/lvgl.a" "$bau"/o/*.o
fi
clang "${flags[@]}" -c rack-monitor/font_medium.c -o "$bau/font_medium.o" &
clang "${flags[@]}" -c rack-monitor/font_bold.c -o "$bau/font_bold.o" &
clang "${flags[@]}" -c rack-monitor/lv_speicher.c -o "$bau/lv_speicher.o" &
wait
clang++ -std=c++17 "${flags[@]}" vorschau/main.cpp rack-monitor/{ui,kuma,config}.cpp "$bau"/{font_medium,font_bold,lv_speicher}.o "$bau/lvgl.a" -o "$bau/vorschau"
rm -f "$bau"/*.ppm
if [[ "${1:-}" == live ]]; then
  api="${2:?Adresse von Uptime Kuma fehlt}/api/status-page"
  seite="${3:?Kuerzel der Statusseite fehlt}"
  curl -fsS -m 10 "$api/$seite" -o "$bau/seite.json"
  curl -fsS -m 10 "$api/heartbeat/$seite" -o "$bau/beats.json"
  "$bau/vorschau" "$bau" "$bau/seite.json" "$bau/beats.json"
else
  "$bau/vorschau" "$bau"
fi
python3 -I - "$bau" vorschau/bilder <<'P'
import glob, os, struct, sys, zlib
for pfad in sorted(glob.glob(sys.argv[1] + "/*.ppm")):
    kopf, _, _, daten = open(pfad, "rb").read().split(b"\n", 3)
    zeilen = b"".join(b"\0" + daten[y * 1440:(y + 1) * 1440] for y in range(320))
    teil = lambda t, d: struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    name = os.path.basename(pfad)[:-4] + ".png"
    open(os.path.join(sys.argv[2], name), "wb").write(b"\x89PNG\r\n\x1a\n" + teil(b"IHDR", struct.pack(">IIBBBBB", 480, 320, 8, 2, 0, 0, 0)) + teil(b"IDAT", zlib.compress(zeilen, 9)) + teil(b"IEND", b""))
P
