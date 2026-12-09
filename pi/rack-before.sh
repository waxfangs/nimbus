#!/bin/sh
# Runs before RACK starts on the Pi box.
BOOT=/boot/firmware
[ -d "$BOOT" ] || BOOT=/boot

# An update: a "rack-update" folder on the bootfs drive holding a new rack.
if [ -f "$BOOT/rack-update/rack" ]; then
    cp "$BOOT/rack-update/rack" /opt/rack/rack.new && chmod +x /opt/rack/rack.new && mv /opt/rack/rack.new /opt/rack/rack
    for f in README.txt README-PI.txt rack-before.sh rack-after.sh; do
        [ -f "$BOOT/rack-update/$f" ] && cp "$BOOT/rack-update/$f" /opt/rack/
    done
    rm -rf "$BOOT/rack-update"
    echo "$(date): updated from rack-update" >> /opt/rack/updates.txt
fi

# Settings live on the bootfs drive, so any computer can edit them.
if [ ! -f "$BOOT/rack-controls.cfg" ] && [ -f /opt/rack/controls.default.cfg ]; then
    cp /opt/rack/controls.default.cfg "$BOOT/rack-controls.cfg"
fi

# Full speed all the time: no slow ramp-ups mid-note.
for g in /sys/devices/system/cpu/cpufreq/policy*/scaling_governor; do
    [ -w "$g" ] && echo performance > "$g"
done
exit 0
