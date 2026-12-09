#!/bin/sh
# Runs before SKIFF starts on the Pi box.
BOOT=/boot/firmware
[ -d "$BOOT" ] || BOOT=/boot

# An update: a "skiff-update" folder on the bootfs drive holding a new skiff.
if [ -f "$BOOT/skiff-update/skiff" ]; then
    cp "$BOOT/skiff-update/skiff" /opt/skiff/skiff.new && chmod +x /opt/skiff/skiff.new && mv /opt/skiff/skiff.new /opt/skiff/skiff
    for f in README.txt README-PI.txt skiff-before.sh skiff-after.sh; do
        [ -f "$BOOT/skiff-update/$f" ] && cp "$BOOT/skiff-update/$f" /opt/skiff/
    done
    rm -rf "$BOOT/skiff-update"
    echo "$(date): updated from skiff-update" >> /opt/skiff/updates.txt
fi

# Settings live on the bootfs drive, so any computer can edit them.
if [ ! -f "$BOOT/skiff-controls.cfg" ] && [ -f /opt/skiff/controls.default.cfg ]; then
    cp /opt/skiff/controls.default.cfg "$BOOT/skiff-controls.cfg"
fi

# Full speed all the time: no slow ramp-ups mid-note.
for g in /sys/devices/system/cpu/cpufreq/policy*/scaling_governor; do
    [ -w "$g" ] && echo performance > "$g"
done
exit 0
