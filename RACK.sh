#!/bin/bash
# RACK - a portable effects rack: synth in, ambient effects, headphones out
GAMEDIR="$(cd "$(dirname "$0")/rack" && pwd)"
cd "$GAMEDIR" || exit 1
# Coming from Tacklebox or Nimbus (the old names)? Bring patches and settings across, once.
PORTS="$(dirname "$GAMEDIR")"
for old in tacklebox nimbus; do
    for f in patches.txt state.txt; do
        [ -f "$PORTS/$old/$f" ] && [ ! -f "$GAMEDIR/$f" ] && cp "$PORTS/$old/$f" "$GAMEDIR/$f"
    done
done
chmod +x ./rack
./rack > "$GAMEDIR/log.txt" 2>&1
