#!/bin/sh
# Runs after SKIFF stops on the Pi box. systemd passes how it ended in $EXIT_STATUS.
BOOT=/boot/firmware
[ -d "$BOOT" ] || BOOT=/boot

# A copy of the log where any computer can read it.
[ -f /opt/skiff/skiff-log.txt ] && cp /opt/skiff/skiff-log.txt "$BOOT/skiff-log.txt" 2>/dev/null
sync

case "$EXIT_STATUS" in
    10) systemctl poweroff ;;                                   # Select + Start, then A
    0)  systemctl --no-block start getty@tty1.service 2>/dev/null ;;   # quit: the text login comes back
esac
exit 0
