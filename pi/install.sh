#!/bin/sh
# Installs RACK on Raspberry Pi OS Lite (64-bit), so the Pi turns on straight
# into RACK. The ready-made card image already has this done; this is for
# putting RACK on a card you set up yourself:
#     sudo sh install.sh
# Run it again any time to update; your patches and settings are kept.
set -e
[ "$(id -u)" = 0 ] || exec sudo sh "$0" "$@"
HERE="$(cd "$(dirname "$0")" && pwd)"
BOOT=/boot/firmware
[ -d "$BOOT" ] || BOOT=/boot

echo "RACK: installing the libraries it needs"
apt-get install -y --no-install-recommends libsdl2-2.0-0 alsa-utils

echo "RACK: copying to /opt/rack"
mkdir -p /opt/rack
cp "$HERE/rack" /opt/rack/rack.new && chmod +x /opt/rack/rack.new && mv /opt/rack/rack.new /opt/rack/rack
for f in README.txt README-PI.txt rack-before.sh rack-after.sh; do
    [ -f "$HERE/$f" ] && cp "$HERE/$f" /opt/rack/
done
cp "$HERE/controls.cfg" /opt/rack/controls.default.cfg

# Settings live on the bootfs drive (rack-controls.cfg), so any computer can edit them.
[ -f "$BOOT/rack-controls.cfg" ] || cp "$HERE/controls.cfg" "$BOOT/rack-controls.cfg"
ln -sf "$BOOT/rack-controls.cfg" /opt/rack/controls.cfg

echo "RACK: starting at power-on"
cp "$HERE/rack.service" /etc/systemd/system/rack.service
systemctl enable rack.service

# A quiet start: no scrolling text or blinking cursor before RACK appears.
CMD="$BOOT/cmdline.txt"
if [ -f "$CMD" ]; then
    for opt in quiet loglevel=3 logo.nologo vt.global_cursor_default=0; do
        grep -qw -- "$opt" "$CMD" || sed -i "1 s/\$/ $opt/" "$CMD"
    done
fi

echo
echo "RACK is installed. Restart the Pi (sudo reboot) and it comes up in RACK."
