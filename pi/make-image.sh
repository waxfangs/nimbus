#!/bin/bash
# Builds skiff-pi.img.xz: Raspberry Pi OS Lite (64-bit) with SKIFF installed,
# ready to write to a card with Raspberry Pi Imager. Runs on the GitHub build
# machine (Linux, as root, with qemu-user-static for running ARM programs).
#     sudo bash pi/make-image.sh dist-pi/skiff skiff-pi.img.xz
set -euo pipefail
PKG="$(cd "$1" && pwd)"
OUT="$(realpath -m "$2")"
WORK="$(mktemp -d)"
MNT="$WORK/root"
LOOP=""

cleanup() {
    set +e
    for m in dev/pts dev proc sys boot/firmware ""; do
        mountpoint -q "$MNT/$m" && umount -l "$MNT/$m"
    done
    [ -n "$LOOP" ] && losetup -d "$LOOP"
    rm -rf "$WORK"
}
trap cleanup EXIT

echo "== downloading Raspberry Pi OS Lite (64-bit)"
curl -fsSL --retry 3 -o "$WORK/os.img.xz" https://downloads.raspberrypi.com/raspios_lite_arm64_latest
xz -d "$WORK/os.img.xz"
IMG="$WORK/os.img"

echo "== making room"
truncate -s +768M "$IMG"
LOOP="$(losetup -Pf --show "$IMG")"
parted -s "$LOOP" resizepart 2 100%
e2fsck -pf "${LOOP}p2" || [ $? -le 1 ]
resize2fs "${LOOP}p2"

mkdir -p "$MNT"
mount "${LOOP}p2" "$MNT"
mount "${LOOP}p1" "$MNT/boot/firmware"
mount --bind /dev "$MNT/dev"
mount --bind /dev/pts "$MNT/dev/pts"
mount -t proc proc "$MNT/proc"
mount -t sysfs sys "$MNT/sys"
cp /usr/bin/qemu-aarch64-static "$MNT/usr/bin/" 2>/dev/null || true
cp -a "$MNT/etc/resolv.conf" "$WORK/resolv.conf.saved" 2>/dev/null || true
rm -f "$MNT/etc/resolv.conf"
cp -L /etc/resolv.conf "$MNT/etc/resolv.conf"
[ -f /run/systemd/resolve/resolv.conf ] && cp /run/systemd/resolve/resolv.conf "$MNT/etc/resolv.conf"

echo "== installing SKIFF"
mkdir -p "$MNT/tmp/skiff-install"
cp -a "$PKG/." "$MNT/tmp/skiff-install/"
chroot "$MNT" /bin/bash -euxc '
    export DEBIAN_FRONTEND=noninteractive
    apt-get update -qq
    sh /tmp/skiff-install/install.sh
    # a login for tinkering with a keyboard: skiff / skiff
    if ! id skiff >/dev/null 2>&1; then
        useradd -m -s /bin/bash -G sudo,audio,video,input,plugdev skiff
    fi
    echo "skiff:skiff" | chpasswd
    # no first-boot questions: the card starts straight into SKIFF
    systemctl disable userconfig.service 2>/dev/null || true
    systemctl mask userconfig.service 2>/dev/null || true
    apt-get clean
    rm -rf /tmp/skiff-install /var/lib/apt/lists/*
'
echo "skiff:$(openssl passwd -6 skiff)" > "$MNT/boot/firmware/userconf.txt"
echo "SKIFF $(cat "$PKG/VERSION" 2>/dev/null || echo '') built $(date -u +%Y-%m-%d)" > "$MNT/boot/firmware/skiff-version.txt"

echo "== checking"
test -x "$MNT/opt/skiff/skiff"
test -L "$MNT/etc/systemd/system/multi-user.target.wants/skiff.service"
test -f "$MNT/boot/firmware/skiff-controls.cfg"
chroot "$MNT" /bin/sh -c 'ldd /opt/skiff/skiff' | tee "$WORK/ldd.txt"
! grep -q "not found" "$WORK/ldd.txt"
echo "-- cmdline.txt: $(cat "$MNT/boot/firmware/cmdline.txt")"
echo "-- bootfs: $(ls "$MNT/boot/firmware" | grep -v '\.dtb$' | tr '\n' ' ')"
for f in user-data meta-data network-config; do
    if [ -f "$MNT/boot/firmware/$f" ]; then echo "-- $f:"; grep -vE '^\s*(#|$)' "$MNT/boot/firmware/$f" | head -20 || true; fi
done
if [ -f "$MNT/etc/cloud/cloud.cfg" ]; then echo "-- cloud.cfg users:"; grep -A4 -E '^(users|  default_user)' "$MNT/etc/cloud/cloud.cfg" | head -20 || true; fi
echo "-- enabled at boot: $(ls "$MNT/etc/systemd/system/multi-user.target.wants" | tr '\n' ' ')"
echo "-- masked: $(find "$MNT/etc/systemd/system" -maxdepth 1 -lname /dev/null -printf '%f ' )"
echo "-- users: $(awk -F: '$3>=1000 && $3<60000 {print $1"("$3")"}' "$MNT/etc/passwd" | tr '\n' ' ')"

echo "== packing"
rm -f "$MNT/etc/resolv.conf"
[ -e "$WORK/resolv.conf.saved" ] || [ -L "$WORK/resolv.conf.saved" ] && cp -a "$WORK/resolv.conf.saved" "$MNT/etc/resolv.conf"
rm -f "$MNT/usr/bin/qemu-aarch64-static"
sync
for m in dev/pts dev proc sys boot/firmware; do umount "$MNT/$m"; done
umount "$MNT"
e2fsck -pf "${LOOP}p2" || [ $? -le 1 ]
losetup -d "$LOOP"; LOOP=""
xz -T0 -6 -c "$IMG" > "$OUT"
ls -lh "$OUT"
