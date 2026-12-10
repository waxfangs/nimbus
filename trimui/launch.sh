#!/bin/sh
# SKIFF on the stock TrimUI system (Brick Pro, Brick, Smart Pro).
# Everything SKIFF writes (patches, settings, logs) stays in this folder.
DIR="$(cd "$(dirname "$0")" && pwd)"
cd "$DIR" || exit 1
export SKIFF_PLATFORM=trimui-stock
export LD_LIBRARY_PATH="$DIR/lib:/usr/trimui/lib:/usr/lib:$LD_LIBRARY_PATH"
export HOME="$DIR"
chmod +x ./skiff 2>/dev/null

# Coming from RACK (the old name)? Bring patches, settings and buttons across, once.
if [ -d "$DIR/../RACK" ] && [ ! -f "$DIR/.moved-from-rack" ]; then
    for f in patches.txt state.txt pad.cfg controls.cfg; do
        [ -f "$DIR/../RACK/$f" ] && cp "$DIR/../RACK/$f" "$DIR/$f"
    done
    touch "$DIR/.moved-from-rack"
fi

# A note of what this system looks like, for when something needs fixing.
{
    echo "=== SKIFF launch $(date)"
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

# Full speed while SKIFF runs. The stock system slows the processor and lets it
# nap whenever there's little to do, and waking up can stall the sound for longer
# than its buffers hold (pops). Note what's set now, hold the CPU at full speed with
# no deep naps, and put everything back afterwards, even if SKIFF stops unexpectedly.
SAVED="$DIR/.cpu-saved"
SYS="${SKIFF_SYS:-/sys}"   # (tests point this at a pretend system)
cpu_report() {
    for p in $SYS/devices/system/cpu/cpufreq/policy* $SYS/devices/system/cpu/cpu[0-9]*/cpufreq; do
        [ -f "$p/scaling_governor" ] || continue
        echo "  $p: $(cat $p/scaling_governor) $(cat $p/scaling_min_freq 2>/dev/null)-$(cat $p/scaling_max_freq 2>/dev/null) kHz, now $(cat $p/scaling_cur_freq 2>/dev/null)"
    done
    n=0; off=0
    for s in $SYS/devices/system/cpu/cpu[0-9]*/cpuidle/state[1-9]*/disable; do
        [ -f "$s" ] || continue
        n=$((n + 1)); [ "$(cat $s)" = "1" ] && off=$((off + 1))
    done
    echo "  deep naps: $n states, $off switched off"
}
cpu_fast() {
    # note everything first, then change it: several of these paths are the same setting
    : > "$SAVED"
    for p in $SYS/devices/system/cpu/cpufreq/policy* $SYS/devices/system/cpu/cpu[0-9]*/cpufreq; do
        [ -f "$p/scaling_governor" ] || continue
        echo "gov $p $(cat $p/scaling_governor)" >> "$SAVED"
        echo "min $p $(cat $p/scaling_min_freq)" >> "$SAVED"
    done
    for s in $SYS/devices/system/cpu/cpu[0-9]*/cpuidle/state[1-9]*/disable; do
        [ -f "$s" ] && echo "idle $s $(cat $s)" >> "$SAVED"
    done
    for p in $SYS/devices/system/cpu/cpufreq/policy* $SYS/devices/system/cpu/cpu[0-9]*/cpufreq; do
        [ -f "$p/scaling_governor" ] || continue
        grep -qw performance "$p/scaling_available_governors" 2>/dev/null && echo performance > "$p/scaling_governor" 2>/dev/null
        cat "$p/cpuinfo_max_freq" > "$p/scaling_min_freq" 2>/dev/null
    done
    for s in $SYS/devices/system/cpu/cpu[0-9]*/cpuidle/state[1-9]*/disable; do
        [ -f "$s" ] && echo 1 > "$s" 2>/dev/null
    done
}
cpu_restore() {
    [ -f "$SAVED" ] || return
    while read kind path val; do
        case "$kind" in
            gov) echo "$val" > "$path/scaling_governor" 2>/dev/null ;;
            min) echo "$val" > "$path/scaling_min_freq" 2>/dev/null ;;
            idle) echo "$val" > "$path" 2>/dev/null ;;
        esac
    done < "$SAVED"
    rm -f "$SAVED"
}
cpu_restore   # left over from a run that didn't finish? put it back first
trap 'cpu_restore; sync; exit' INT TERM HUP

{ echo "--- cpu before"; cpu_report; } >> launch-log.txt 2>&1
cpu_fast
{ echo "--- cpu while SKIFF runs"; cpu_report; } >> launch-log.txt 2>&1

./skiff >> launch-log.txt 2>&1
code=$?
{ echo "--- cpu at the end (before putting it back)"; cpu_report; } >> launch-log.txt 2>&1
cpu_restore
{ echo "--- cpu put back"; cpu_report; } >> launch-log.txt 2>&1
echo "=== exit $code" >> launch-log.txt
sync
