#!/bin/sh
# Installs SKIFF on Raspberry Pi OS Lite (64-bit), so the Pi turns on straight
# into SKIFF. The ready-made card image already has this done; this is for
# putting SKIFF on a card you set up yourself:
#     sudo sh install.sh
# Run it again any time to update; your patches and settings are kept.
set -e
[ "$(id -u)" = 0 ] || exec sudo sh "$0" "$@"
HERE="$(cd "$(dirname "$0")" && pwd)"
BOOT=/boot/firmware
[ -d "$BOOT" ] || BOOT=/boot

echo "SKIFF: installing the libraries it needs"
apt-get install -y --no-install-recommends libsdl2-2.0-0 alsa-utils

echo "SKIFF: copying to /opt/skiff"
mkdir -p /opt/skiff
cp "$HERE/skiff" /opt/skiff/skiff.new && chmod +x /opt/skiff/skiff.new && mv /opt/skiff/skiff.new /opt/skiff/skiff
for f in README.txt README-PI.txt skiff-before.sh skiff-after.sh; do
    [ -f "$HERE/$f" ] && cp "$HERE/$f" /opt/skiff/
done
cp "$HERE/controls.cfg" /opt/skiff/controls.default.cfg

# Coming from RACK (the old name)? Bring patches and settings across, once,
# and stop the old one starting at power-on.
if [ -d /opt/rack ]; then
    for f in patches.txt state.txt pad.cfg; do
        [ -f /opt/rack/$f ] && [ ! -f /opt/skiff/$f ] && cp /opt/rack/$f /opt/skiff/$f
    done
    [ -f "$BOOT/rack-controls.cfg" ] && [ ! -f "$BOOT/skiff-controls.cfg" ] && mv "$BOOT/rack-controls.cfg" "$BOOT/skiff-controls.cfg"
    systemctl disable rack.service 2>/dev/null
    rm -f /etc/systemd/system/rack.service
fi

# Settings live on the bootfs drive (skiff-controls.cfg), so any computer can edit them.
[ -f "$BOOT/skiff-controls.cfg" ] || cp "$HERE/controls.cfg" "$BOOT/skiff-controls.cfg"
ln -sf "$BOOT/skiff-controls.cfg" /opt/skiff/controls.cfg

echo "SKIFF: starting at power-on"
cp "$HERE/skiff.service" /etc/systemd/system/skiff.service
systemctl enable skiff.service

# A quiet start: no scrolling text or blinking cursor before SKIFF appears.
CMD="$BOOT/cmdline.txt"
if [ -f "$CMD" ]; then
    for opt in quiet loglevel=3 logo.nologo vt.global_cursor_default=0; do
        grep -qw -- "$opt" "$CMD" || sed -i "1 s/\$/ $opt/" "$CMD"
    done
fi

echo
echo "SKIFF is installed. Restart the Pi (sudo reboot) and it comes up in SKIFF."
