#!/usr/bin/env bash
# Baut die Firmware und legt sie als eine Datei unter firmware/rack-monitor.bin ab.
# Mit "./bauen.sh flash" wird sie danach auf das angeschlossene Display geschrieben.
set -euo pipefail
cd "$(dirname "$0")"
fqbn="esp32:esp32:esp32s3:FlashSize=16M,PartitionScheme=app3M_fat9M_16MB,PSRAM=opi,CDCOnBoot=cdc"
flags="-DLV_CONF_PATH=\"$PWD/rack-monitor/lv_conf.h\""
build="${TMPDIR:-/tmp}/rack-monitor-build"

arduino-cli compile -b "$fqbn" --build-path "$build" --warnings default \
  --build-property "compiler.c.extra_flags=$flags" \
  --build-property "compiler.cpp.extra_flags=$flags" \
  --build-property "compiler.S.extra_flags=$flags" rack-monitor
mkdir -p firmware
cp "$build/rack-monitor.ino.merged.bin" firmware/rack-monitor.bin

if [[ "${1:-}" == flash ]]; then
  # macOS: /dev/cu.*, Linux: /dev/ttyACM* oder /dev/ttyUSB*
  port="${2:-$(ls /dev/cu.usbmodem* /dev/cu.usbserial* /dev/cu.wchusbserial* /dev/ttyACM* /dev/ttyUSB* 2>/dev/null | head -1 || true)}"
  [[ -n "$port" ]] || { echo "Kein Display gefunden: USB-Kabel (mit Datenleitungen) pruefen." >&2; exit 1; }
  arduino-cli upload -b "$fqbn" --input-dir "$build" -p "$port" rack-monitor
fi
