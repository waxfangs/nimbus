#!/bin/bash
# Tacklebox - a portable effects box: synth in, ambient effects, headphones out
GAMEDIR="$(cd "$(dirname "$0")/tacklebox" && pwd)"
cd "$GAMEDIR" || exit 1
# Coming from Nimbus (the old name)? Bring its patches and settings across, once.
OLD="$(dirname "$GAMEDIR")/nimbus"
for f in patches.txt state.txt; do
    [ -f "$OLD/$f" ] && [ ! -f "$GAMEDIR/$f" ] && cp "$OLD/$f" "$GAMEDIR/$f"
done
chmod +x ./tacklebox
./tacklebox > "$GAMEDIR/log.txt" 2>&1
