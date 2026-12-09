#!/bin/bash
# SKIFF - a portable effects rack: synth in, ambient effects, headphones out
GAMEDIR="$(cd "$(dirname "$0")/skiff" && pwd)"
cd "$GAMEDIR" || exit 1
# Coming from RACK, Tacklebox or Nimbus (the old names)? Bring patches and settings across, once.
PORTS="$(dirname "$GAMEDIR")"
for old in rack tacklebox nimbus; do
    for f in patches.txt state.txt; do
        [ -f "$PORTS/$old/$f" ] && [ ! -f "$GAMEDIR/$f" ] && cp "$PORTS/$old/$f" "$GAMEDIR/$f"
    done
done
chmod +x ./skiff
./skiff > "$GAMEDIR/log.txt" 2>&1
