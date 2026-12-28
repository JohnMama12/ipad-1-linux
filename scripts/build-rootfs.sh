#!/usr/bin/env bash
# Reproducible Alpine 3.25.1 (armhf) rootfs builder for iPad 1 (iPad1,1 / k48ap).
# Applies all desktop, button daemon, printk-silencing, and gdk-pixbuf 2.42.12
# (glycin-free) fixes, then outputs a clean rootfs tarball ready for a USB flash
# drive formatted as ext4 with label "ipad1-rootfs".
#
# Requirements on host: bash, sudo, docker (with linux/arm/v7 binfmt/qemu), tar, sha256sum
#
# Usage:
#   ./scripts/build-rootfs.sh [output-tarball]
#   (default output: ./release/ipad1-rootfs-alpine325.tar.gz)

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
DESKTOP_DIR="$REPO_ROOT/desktop-work"

ALPINE_VER="3.25.1"
PIXBUF_ALPINE_VER="3.22"
ARCH="armhf"
STAGE="${WORK_DIR:-$REPO_ROOT/build-rootfs-work}/stage"
BUILD_IMG="ipad1-armhf-build"
OUT_TAR="${1:-$REPO_ROOT/release/ipad1-rootfs-alpine325.tar.gz}"

mkdir -p "$(dirname "$OUT_TAR")" "$(dirname "$STAGE")"

echo "=== [1/6] Cleaning staging dir: $STAGE ==="
sudo rm -rf "$STAGE"
mkdir -p "$STAGE"

echo "=== [2/6] Installing Alpine $ALPINE_VER ($ARCH) packages ==="
sudo docker run --rm \
    -v "$STAGE:/rootfs:rw" \
    "alpine:$ALPINE_VER" sh -euc '
MAIN_REPO="https://dl-cdn.alpinelinux.org/alpine/v3.25/main"
COMM_REPO="https://dl-cdn.alpinelinux.org/alpine/v3.25/community"
PKGS="alpine-base eudev xorg-server xf86-video-fbdev xinit xf86-input-evdev openbox tint2 onboard lxterminal nano gnuchess sudo dbus netsurf pcmanfm arandr brightnessctl hicolor-icon-theme"
apk --arch '"$ARCH"' --allow-untrusted \
    --repository "$MAIN_REPO" --repository "$COMM_REPO" update
apk --arch '"$ARCH"' --allow-untrusted \
    --repository "$MAIN_REPO" --repository "$COMM_REPO" \
    --root /rootfs add --initdb
apk --arch '"$ARCH"' --allow-untrusted \
    --repository "$MAIN_REPO" --repository "$COMM_REPO" \
    --root /rootfs add $PKGS || true

# Create busybox applet symlinks (armhf triggers cannot exec on x86 hosts)
if [ -f /rootfs/etc/busybox-paths.d/busybox ]; then
    while IFS= read -r p; do
        [ -n "$p" ] || continue
        mkdir -p "/rootfs/$(dirname "$p")"
        ln -sf /bin/busybox "/rootfs/$p"
    done < /rootfs/etc/busybox-paths.d/busybox
fi
'

echo "=== [3/6] Replacing gdk-pixbuf 2.44 (glycin) with gdk-pixbuf 2.42.12 from Alpine $PIXBUF_ALPINE_VER ==="
sudo docker run --rm --platform linux/arm/v7 \
    -v "$STAGE:/rootfs:rw" \
    "alpine:$PIXBUF_ALPINE_VER" sh -euc '
apk add --no-cache gdk-pixbuf >/dev/null
rm -f /rootfs/usr/lib/libgdk_pixbuf-2.0.so.0*
cp -a /usr/lib/libgdk_pixbuf-2.0.so.0* /rootfs/usr/lib/
mkdir -p /rootfs/usr/lib/gdk-pixbuf-2.0/2.10.0/loaders
rm -f /rootfs/usr/lib/gdk-pixbuf-2.0/2.10.0/loaders/*
cp -a /usr/lib/gdk-pixbuf-2.0/2.10.0/loaders/* /rootfs/usr/lib/gdk-pixbuf-2.0/2.10.0/loaders/
cp -a /usr/lib/gdk-pixbuf-2.0/2.10.0/loaders.cache /rootfs/usr/lib/gdk-pixbuf-2.0/2.10.0/loaders.cache
if [ -f /rootfs/usr/share/glycin-loaders/2+/conf.d/glycin-image-rs.conf ]; then
    mv /rootfs/usr/share/glycin-loaders/2+/conf.d/glycin-image-rs.conf \
       /rootfs/usr/share/glycin-loaders/2+/conf.d/glycin-image-rs.conf.disabled
fi
'

echo "=== [3b/6] Building and installing the project PNG loader (gdk-pixbuf 2.42 ABI) ==="
sudo docker run --rm --platform linux/arm/v7 \
    -v "$DESKTOP_DIR:/src:rw" \
    -v "$STAGE:/rootfs:rw" \
    "alpine:$PIXBUF_ALPINE_VER" sh -euc '
cd /src
sh ./build_png_loader.sh
install -m 755 /src/libpixbufloader-png.so \
    /rootfs/usr/lib/gdk-pixbuf-2.0/2.10.0/loaders/libpixbufloader-png.so
rm -f /src/libpixbufloader-png.so
'
sudo docker run --rm --platform linux/arm/v7 \
    -v "$STAGE:/rootfs:rw" \
    "alpine:$PIXBUF_ALPINE_VER" sh -euc '
chroot /rootfs /usr/bin/gdk-pixbuf-query-loaders \
    > /rootfs/usr/lib/gdk-pixbuf-2.0/2.10.0/loaders.cache
'

echo "=== [4/6] Building ipad1-buttond and ipad1-desktopd (arm/v7) ==="
sudo docker build --platform linux/arm/v7 -t "$BUILD_IMG" "$DESKTOP_DIR"
sudo docker run --rm --platform linux/arm/v7 \
    -v "$DESKTOP_DIR:/src:rw" \
    -w /src \
    "$BUILD_IMG" /bin/sh /src/build.sh

echo "=== [5/6] Installing configs, scripts, wallpaper, and daemons ==="
sudo mkdir -p \
    "$STAGE/etc/X11/xorg.conf.d" \
    "$STAGE/etc/profile.d" \
    "$STAGE/usr/local/bin" \
    "$STAGE/usr/share/ipad1" \
    "$STAGE/usr/share/licenses/ipad1" \
    "$STAGE/usr/share/applications" \
    "$STAGE/root/.config/openbox" \
    "$STAGE/root/.config/tint2" \
    "$STAGE/root/.config/pcmanfm/default" \
    "$STAGE/root/.config/libfm" \
    "$STAGE/root/Desktop" \
    "$STAGE/root/Documents" \
    "$STAGE/root/Templates" \
    "$STAGE/var/log" "$STAGE/var/lib" "$STAGE/run" "$STAGE/tmp" \
    "$STAGE/proc" "$STAGE/sys" "$STAGE/dev/pts" "$STAGE/dev/shm" "$STAGE/mnt"

sudo install -m 755 "$DESKTOP_DIR/ipad1-buttond" "$STAGE/usr/local/bin/ipad1-buttond"
sudo install -m 755 "$DESKTOP_DIR/ipad1-desktopd" "$STAGE/usr/local/bin/ipad1-desktopd"
sudo install -m 755 "$DESKTOP_DIR/ipad1-startmenu" "$STAGE/usr/local/bin/ipad1-startmenu"
sudo install -m 755 "$DESKTOP_DIR/ipad1-sysinit.sh" "$STAGE/usr/local/bin/ipad1-sysinit.sh"
sudo install -m 644 "$DESKTOP_DIR/ipad1-startx.sh" "$STAGE/etc/profile.d/ipad1-startx.sh"
sudo install -m 644 "$DESKTOP_DIR/ipad1-start.desktop" "$STAGE/usr/share/applications/ipad1-start.desktop"
sudo install -m 644 "$DESKTOP_DIR/wallpaper.png" "$STAGE/usr/share/ipad1/wallpaper.png"

# Ship license texts with the rootfs binaries (GPL-2.0, GPL-3.0, LGPL, MIT)
sudo install -m 644 \
    "$REPO_ROOT/LICENSE.GPL-2.0.txt" \
    "$REPO_ROOT/LICENSE.GPL-3.0.txt" \
    "$REPO_ROOT/LICENSE.LGPL-2.1.txt" \
    "$REPO_ROOT/LICENSE.LGPL-3.0.txt" \
    "$REPO_ROOT/LICENSE.MIT.txt" \
    "$STAGE/usr/share/licenses/ipad1/"

sudo install -m 644 "$DESKTOP_DIR/autostart.new" "$STAGE/root/.config/openbox/autostart"
sudo install -m 644 "$DESKTOP_DIR/rc.xml" "$STAGE/root/.config/openbox/rc.xml"
sudo install -m 644 "$DESKTOP_DIR/menu.xml" "$STAGE/root/.config/openbox/menu.xml"
sudo install -m 644 "$DESKTOP_DIR/tint2rc" "$STAGE/root/.config/tint2/tint2rc"
sudo install -m 644 "$DESKTOP_DIR/pcmanfm.conf" "$STAGE/root/.config/pcmanfm/default/pcmanfm.conf"
sudo install -m 644 "$DESKTOP_DIR/desktop-items-0.conf" "$STAGE/root/.config/pcmanfm/default/desktop-items-0.conf"
sudo install -m 644 "$DESKTOP_DIR/libfm.conf" "$STAGE/root/.config/libfm/libfm.conf"

sudo install -m 644 "$DESKTOP_DIR/Readme.txt" "$STAGE/root/Desktop/Readme.txt"
sudo install -m 755 "$DESKTOP_DIR/Trash.desktop" "$STAGE/root/Desktop/Trash.desktop"
sudo ln -sfn /root "$STAGE/root/Desktop/Home"

# Ensure Xorg uses fbdev + evdev
sudo tee "$STAGE/etc/X11/xorg.conf.d/10-fbdev.conf" >/dev/null <<'EOF'
Section "Device"
    Identifier      "fbdev"
    Driver          "fbdev"
    Option          "ShadowFB"      "on"
    Option          "SwapbuffersWait" "off"
EndSection

Section "Monitor"
    Identifier      "Configured Monitor"
EndSection

Section "Screen"
    Identifier      "Default Screen"
    Device          "fbdev"
    Monitor         "Configured Monitor"
    SubSection "Display"
        Depth 24
    EndSubSection
EndSection
EOF

sudo tee "$STAGE/etc/X11/xorg.conf.d/10-input.conf" >/dev/null <<'EOF'
Section "InputClass"
    Identifier      "keyboard-all"
    MatchIsKeyboard "on"
    Driver          "evdev"
EndSection

Section "InputClass"
    Identifier      "mouse-all"
    MatchIsPointer  "on"
    Driver          "evdev"
EndSection
EOF

# Label-based fstab so any flash drive labeled "ipad1-rootfs" boots cleanly
sudo tee "$STAGE/etc/fstab" >/dev/null <<'EOF'
LABEL=ipad1-rootfs  /          ext4    defaults,noatime  0  1
proc                /proc      proc    defaults          0  0
sysfs               /sys       sysfs   defaults          0  0
devpts              /dev/pts   devpts  gid=5,mode=620    0  0
tmpfs               /tmp       tmpfs   defaults          0  0
EOF

sudo tee "$STAGE/etc/inittab" >/dev/null <<'EOF'
# iPad1 busybox init
::sysinit:/bin/hostname ipad1
::sysinit:/bin/sh /usr/local/bin/ipad1-sysinit.sh
::sysinit:/bin/sh /usr/local/bin/ipad1-firstboot.sh

# tty1: auto-login root shell; /etc/profile.d/ipad1-startx.sh starts X
tty1::respawn:-/bin/sh
tty2::respawn:/sbin/getty 38400 tty2
tty3::respawn:/sbin/getty 38400 tty3

::ctrlaltdel:/sbin/reboot
::shutdown:/bin/umount -a -r
EOF

sudo tee "$STAGE/usr/local/bin/ipad1-firstboot.sh" >/dev/null <<'EOF'
#!/bin/sh
PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
export PATH
[ -e /var/lib/ipad1-firstboot-done ] && exit 0
exec >/var/log/ipad1-firstboot.log 2>&1
[ -x /usr/bin/fc-cache ] && fc-cache -s -f
[ -x /usr/bin/glib-compile-schemas ] && glib-compile-schemas /usr/share/glib-2.0/schemas
[ -x /usr/bin/update-mime-database ] && update-mime-database /usr/share/mime
[ -x /usr/bin/dbus-uuidgen ] && dbus-uuidgen --ensure
touch /var/lib/ipad1-firstboot-done
EOF
sudo chmod 755 "$STAGE/usr/local/bin/ipad1-firstboot.sh"

sudo tee "$STAGE/root/.xinitrc" >/dev/null <<'EOF'
#!/bin/sh
exec openbox-session
EOF
sudo chmod 755 "$STAGE/root/.xinitrc"

sudo tee "$STAGE/root/.profile" >/dev/null <<'EOF'
# X autostart is handled by /etc/profile.d/ipad1-startx.sh
EOF

# Remove stale build artifacts in desktop-work so the git tree stays clean
sudo rm -f "$DESKTOP_DIR/ipad1-buttond" "$DESKTOP_DIR/ipad1-desktopd"
sudo chown -R root:root "$STAGE/etc" "$STAGE/root" "$STAGE/usr/share/licenses"

echo "=== [6/6] Packing clean tarball: $OUT_TAR ==="
sudo tar -czf "$OUT_TAR" \
    --numeric-owner \
    --exclude='./var/log/*' \
    --exclude='./tmp/*' \
    --exclude='./run/*' \
    --exclude='./proc/*' \
    --exclude='./sys/*' \
    --exclude='./dev/*' \
    -C "$STAGE" .

ls -lh "$OUT_TAR"
sha256sum "$OUT_TAR" | tee "${OUT_TAR}.sha256"
echo "Done! Extract to an ext4 partition labeled 'ipad1-rootfs' with:"
echo "  sudo tar --numeric-owner -xpf $OUT_TAR -C /mnt/ipad1-rootfs"
