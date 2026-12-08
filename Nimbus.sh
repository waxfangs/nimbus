#!/bin/bash
# Nimbus - a portable effects box: synth in, ambient effects, headphones out
GAMEDIR="$(cd "$(dirname "$0")/nimbus" && pwd)"
cd "$GAMEDIR" || exit 1
chmod +x ./nimbus
./nimbus > "$GAMEDIR/log.txt" 2>&1
