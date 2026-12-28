#!/bin/bash
# Build tiny initramfs with ARM busybox + dynamic linker + PMU module.
# Runs on the Ubuntu build box (cannot execute ARM binaries directly).
#
# Critical details learned from the working initrd617 image:
#  - Busybox applet symlinks must exist (/bin/sh, /bin/mount, /bin/insmod,
#    /bin/switch_root, ...); otherwise busybox init/scripts cannot run anything.
#  - pmu_i2c_probe.ko must be loaded BEFORE waiting for the USB rootfs:
#    it enables PMU VLDO_6 (PP3V3_PORT_ACC), the 3.3V accessory port power.
#    Without it there is no VBUS to the CCK, so no keyboard and no USB drive.
#  - The USB role must be forced to "host" (DT defaults to host too).
#  - /init must be a script running as PID 1 so it can exec switch_root itself.

set -uo pipefail

WORK_DIR="/home/user/ipad1-build-initramfs"
INITRAMFS_DIR="$WORK_DIR/rootfs"
OUTPUT="$WORK_DIR/initramfs-tiny.cpio.gz"
KVER="$(cat /home/user/linux-6.17-ipad1g/include/config/kernel.release 2>/dev/null || echo 6.17.0-rc1+)"
PMU_KO="/home/user/pmu-i2c-probe/pmu_i2c_probe.ko"
OLD_APPLETS="/home/user/initrd617/bin"

echo "=== Building tiny initramfs (kernel $KVER) ==="
echo ""

echo "=== [1/6] Creating directory structure ==="
rm -rf "$WORK_DIR"
mkdir -p "$INITRAMFS_DIR"/{bin,sbin,etc,proc,sys,dev,root,tmp,mnt,lib,lib/modules/$KVER,usr/bin,usr/sbin}
mkdir -p "$INITRAMFS_DIR"/dev/pts

echo "=== [2/6] Extracting ARM busybox from .apk package ==="
mkdir -p /tmp/busybox-armhf-extract
cd /tmp/busybox-armhf-extract
rm -rf ./*
tar xzf /home/user/ipad1-packages/busybox-1.38.0-r13.0c762e45.apk 2>/dev/null

echo "Source busybox architecture:"
file ./bin/busybox

cp ./bin/busybox "$INITRAMFS_DIR/bin/busybox"
chmod +x "$INITRAMFS_DIR/bin/busybox"

echo "=== [3/6] Creating busybox applet symlinks ==="
# Cannot run ARM busybox --list on x86; reuse the symlink names from the
# old working initrd617/bin (all point at busybox) and ensure essentials.
cd "$INITRAMFS_DIR/bin"
n=0
if [ -d "$OLD_APPLETS" ]; then
    for link in "$OLD_APPLETS"/*; do
        [ -L "$link" ] || continue
        name="$(basename "$link")"
        [ "$name" = "busybox" ] && continue
        ln -sf busybox "$name"
        n=$((n + 1))
    done
fi
for applet in sh ash mount umount mkdir sleep insmod modprobe switch_root \
              cat echo ls dmesg mdev dd cp mv rm grep sed awk ln chmod chown \
              poweroff reboot halt sync printf test true false expr; do
    ln -sf busybox "$applet"
done
echo "Applet symlinks created: $n (+ essentials)"

echo "=== [4/6] Copying dynamic linker (ld-musl-armhf.so.1) ==="
mkdir -p "$INITRAMFS_DIR/lib"
cp /tmp/musl-extract/lib/ld-musl-armhf.so.1 "$INITRAMFS_DIR/lib/" 2>/dev/null || \
    { mkdir -p /tmp/musl-extract && cd /tmp/musl-extract && \
      tar xzf "$(ls /home/user/ipad1-packages/musl-1.2*.apk | head -1)" 2>/dev/null && \
      cp ./lib/ld-musl-armhf.so.1 "$INITRAMFS_DIR/lib/"; }
ln -sf ld-musl-armhf.so.1 "$INITRAMFS_DIR/lib/libc.musl-armhf.so.1"
chmod +x "$INITRAMFS_DIR/lib/ld-musl-armhf.so.1"

echo "=== [5/6] Installing PMU VLDO_6 module ==="
if [ ! -f "$PMU_KO" ]; then
    PMU_KO="/home/user/initrd617/lib/modules/$KVER/pmu_i2c_probe.ko"
fi
if [ -f "$PMU_KO" ]; then
    cp "$PMU_KO" "$INITRAMFS_DIR/lib/modules/$KVER/pmu_i2c_probe.ko"
    echo "pmu_i2c_probe.ko installed from $PMU_KO"
    modinfo "$INITRAMFS_DIR/lib/modules/$KVER/pmu_i2c_probe.ko" 2>/dev/null | grep -E 'vermagic|depends|name' || true
else
    echo "WARNING: pmu_i2c_probe.ko not found!" >&2
fi

echo "=== [5b/6] Installing GPIO button driver module ==="
GPIO_KO="/home/user/linux-6.17-ipad1g/drivers/gpio/gpio-s5l8930.ko"
if [ -f "$GPIO_KO" ]; then
    cp "$GPIO_KO" "$INITRAMFS_DIR/lib/modules/$KVER/gpio-s5l8930.ko"
    echo "gpio-s5l8930.ko installed"
    modinfo "$INITRAMFS_DIR/lib/modules/$KVER/gpio-s5l8930.ko" 2>/dev/null | grep -E 'vermagic|name' || true
else
    echo "WARNING: gpio-s5l8930.ko not found!" >&2
fi

echo "=== [6/6] Writing /init script ==="
cat > "$INITRAMFS_DIR/init" <<'INIT_EOF'
#!/bin/sh
export PATH=/bin:/sbin:/usr/bin:/usr/sbin

mount -t proc proc /proc
mount -t sysfs sysfs /sys
mount -t devtmpfs devtmpfs /dev
mkdir -p /dev/pts /dev/shm /tmp /run /mnt
mount -t devpts devpts /dev/pts

echo "=== iPad1 initramfs: enabling USB accessory port power (PMU VLDO_6) ==="
if [ -f /lib/modules/6.17.0-rc1+/pmu_i2c_probe.ko ]; then
    insmod /lib/modules/6.17.0-rc1+/pmu_i2c_probe.ko || echo "WARNING: pmu_i2c_probe insmod failed"
else
    echo "WARNING: pmu_i2c_probe.ko missing"
fi

echo "=== iPad1 initramfs: loading GPIO button driver ==="
if [ -f /lib/modules/6.17.0-rc1+/gpio-s5l8930.ko ]; then
    insmod /lib/modules/6.17.0-rc1+/gpio-s5l8930.ko || echo "WARNING: gpio-s5l8930 insmod failed"
else
    echo "WARNING: gpio-s5l8930.ko missing"
fi

echo "=== iPad1 initramfs: forcing USB host role ==="
for r in /sys/class/usb_role/*/role; do
    [ -e "$r" ] || continue
    echo host > "$r" 2>/dev/null
    echo "usb role=$(cat "$r" 2>/dev/null) ($r)"
done

echo "=== iPad1 initramfs: waiting for USB rootfs /dev/sda1 ==="
i=0
while [ ! -b /dev/sda1 ] && [ "$i" -lt 300 ]; do
    sleep 0.2
    i=$((i + 1))
done

if [ -b /dev/sda1 ]; then
    echo "USB rootfs /dev/sda1 found, mounting ext4..."
    if mount -n -t ext4 -o rw /dev/sda1 /mnt; then
        bootlog() {
            echo "IPAD1-INIT: $*" > /dev/console
            echo "$*" >> /mnt/ipad1-bootlog.txt 2>/dev/null
            sync
        }
        echo "=== iPad1 initramfs bootlog ===" > /mnt/ipad1-bootlog.txt 2>/dev/null
        sync
        bootlog "ext4 mounted rw at /mnt (mount returned)"
        bootlog "checking /mnt/sbin/init"
        ls -la /mnt /mnt/sbin >> /mnt/ipad1-bootlog.txt 2>&1
        sync
        if [ ! -x /mnt/sbin/init ]; then
            bootlog "ERROR: /mnt/sbin/init missing or not executable"
            ls -la /mnt /mnt/sbin
            echo "(staying in initramfs shell)"
            exec sh -i
        fi
        bootlog "/mnt/sbin/init found executable"
        mkdir -p /mnt/proc /mnt/sys /mnt/dev
        bootlog "moving /proc /sys /dev into /mnt"
        if mount --move /proc /mnt/proc 2>/dev/null || mount -o move /proc /mnt/proc 2>/dev/null; then
            bootlog "moved /proc -> /mnt/proc"
        else
            bootlog "WARNING: move /proc failed"
        fi
        if mount --move /sys /mnt/sys 2>/dev/null || mount -o move /sys /mnt/sys 2>/dev/null; then
            bootlog "moved /sys -> /mnt/sys"
        else
            bootlog "WARNING: move /sys failed"
        fi
        if mount --move /dev /mnt/dev 2>/dev/null || mount -o move /dev /mnt/dev 2>/dev/null; then
            bootlog "moved /dev -> /mnt/dev"
        else
            bootlog "WARNING: move /dev failed"
        fi
        bootlog "exec switch_root /mnt /sbin/init"
        exec switch_root /mnt /sbin/init
        bootlog "ERROR: switch_root failed ($?)"
    else
        echo "ERROR: mount ext4 /dev/sda1 failed"
    fi
else
    echo "ERROR: /dev/sda1 not found after 60s"
fi

echo "=== iPad1 initramfs: emergency shell on console ==="
exec sh -i
INIT_EOF
chmod +x "$INITRAMFS_DIR/init"

# Minimal /etc/inittab not needed (script init), keep empty dir only.
rmdir "$INITRAMFS_DIR/etc" 2>/dev/null || true

echo "=== Building cpio.gz initramfs ==="
cd "$INITRAMFS_DIR"
find . -print0 | cpio --null -o -H newc 2>/dev/null | gzip > "$OUTPUT"

INIT_SIZE=$(stat -c%s "$OUTPUT")
echo ""
echo "============================================================"
echo "  TINY INITRAMFS BUILD COMPLETE"
echo "============================================================"
echo "Output: $OUTPUT"
echo "Size:   $INIT_SIZE bytes ($((INIT_SIZE / 1024)) KB)"
echo ""
echo "Files in initramfs (selected):"
ls -la "$INITRAMFS_DIR/init" "$INITRAMFS_DIR/bin/sh" "$INITRAMFS_DIR/bin/insmod" "$INITRAMFS_DIR/bin/switch_root" "$INITRAMFS_DIR/lib/ld-musl-armhf.so.1" "$INITRAMFS_DIR/lib/modules/$KVER/pmu_i2c_probe.ko" "$INITRAMFS_DIR/lib/modules/$KVER/gpio-s5l8930.ko"
echo "Init script:"
file "$INITRAMFS_DIR/init"
echo "Busybox applets count: $(ls "$INITRAMFS_DIR/bin" | wc -l)"
