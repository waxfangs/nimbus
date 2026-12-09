#!/bin/sh
# RACK on the stock TrimUI system (Brick Pro, Brick, Smart Pro).
# Everything RACK writes (patches, settings, logs) stays in this folder.
DIR="$(cd "$(dirname "$0")" && pwd)"
cd "$DIR" || exit 1
export RACK_PLATFORM=trimui-stock
export LD_LIBRARY_PATH="$DIR/lib:/usr/trimui/lib:/usr/lib:$LD_LIBRARY_PATH"
export HOME="$DIR"
chmod +x ./rack 2>/dev/null

# A note of what this system looks like, for when something needs fixing.
{
    echo "=== RACK launch $(date)"
    uname -a
    echo "--- sound cards"; cat /proc/asound/cards
    echo "--- SDL"; ls -l /usr/lib/libSDL2* /usr/trimui/lib/libSDL2* 2>&1
    echo "--- input"; cat /proc/bus/input/devices 2>/dev/null | grep -E "^N:|^H:"
    echo "--- playing sound right now"
    for st in /proc/asound/card*/pcm*p/sub*/status; do
        pid=$(grep owner_pid "$st" 2>/dev/null | awk '{print $3}')
        [ -n "$pid" ] && echo "$st: pid $pid: $(tr '\0' ' ' < /proc/$pid/cmdline 2>/dev/null)"
    done
    echo "--- running"
    for d in /proc/[0-9]*; do
        c=$(tr '\0' ' ' < "$d/cmdline" 2>/dev/null)
        [ -n "$c" ] && echo "${d#/proc/}: $c"
    done
} > launch-log.txt 2>&1

./rack >> launch-log.txt 2>&1
echo "=== exit $?" >> launch-log.txt
sync
