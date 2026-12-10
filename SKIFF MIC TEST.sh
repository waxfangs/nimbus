#!/bin/bash
# SKIFF MIC TEST - records the Brick's built-in mic for about 12 seconds and
# writes mictest.wav and mictest-report.txt into the skiff folder. Nothing plays back.
GAMEDIR="$(cd "$(dirname "$0")/skiff" && pwd)"
cd "$GAMEDIR" || exit 1
chmod +x ./skiff
SKIFF_MICTEST=1 ./skiff > "$GAMEDIR/mictest-log.txt" 2>&1
sync
