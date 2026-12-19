#!/usr/bin/env bash
# Capture a 320x170 (plus simulator chrome) screenshot of the desktop build screen by screen.
# Usage: tools/screen_shot.sh <screen> <out.png> [extra env]
set -euo pipefail
cd "$(dirname "$0")/.."
SCREEN="${1:-home}"; OUT="${2:-/tmp/shot_${SCREEN}.png}"; shift 2 || true
DISP=:93
Xvfb $DISP -screen 0 700x440x24 >/dev/null 2>&1 &
XPID=$!
sleep 0.8
export DISPLAY=$DISP
export FM1ZERO_AUTOSCREEN=$SCREEN
export FM1ZERO_QUIT_AFTER_MS=60000
./build/linux-x86-64/Release/fm1zero "$@" >/tmp/fm1zero_shot.log 2>&1 &
APID=$!
sleep 2.2
if [ -n "${FM1ZERO_SHOT_WAIT:-}" ]; then sleep "$FM1ZERO_SHOT_WAIT"; fi
# 320x170 screen region inside desktop simulator frame: kScreenX=155 kScreenY=21
if command -v import >/dev/null 2>&1; then
  import -window root -crop 320x170+155+21 +repage "$OUT" 2>/dev/null || true
  import -window root "${OUT%.png}_frame.png" 2>/dev/null || true
else
  xwd -root -silent > /tmp/shot.xwd 2>/dev/null || true
  convert /tmp/shot.xwd -crop 320x170+155+21 +repage "$OUT" 2>/dev/null || true
fi
kill $APID 2>/dev/null || true
kill $XPID 2>/dev/null || true
wait $APID 2>/dev/null || true
ls -la "$OUT" 2>/dev/null
