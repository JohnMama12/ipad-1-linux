#!/bin/sh
PATH=/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
export PATH

mkdir -p /run /run/udev /run/user/0 /var/run /var/log /tmp /dev/pts /dev/shm /tmp/.X11-unix /root/.cache /root/.local/share
chmod 1777 /tmp /tmp/.X11-unix
chmod 700 /run/user/0 /root

grep -q " /dev/pts " /proc/mounts || mount -t devpts devpts /dev/pts

# Clean stale X locks / wrong-home artifacts from prior boots.
# .Xauthority-c/-l are xauth lock files; after an unclean shutdown they can
# have mtimes in the future (the iPad RTC starts at 1970), which makes xauth
# block on them for minutes and leave X without an auth cookie (black screen).
rm -f /.Xauthority /.Xauthority-* /.serverauth.* /root/.Xauthority /root/.Xauthority-* /root/.serverauth.* /root/.ICEauthority /root/.ICEauthority-* /tmp/.X*-lock /tmp/.X11-unix/X* 2>/dev/null
rm -rf /.cache 2>/dev/null
rm -f /var/log/ipad1-buttond.log /var/log/ipad1-buttond-diag.log /var/log/ipad1-desktopd.log /var/log/ipad1-pcmanfm.log /var/log/ipad1-usbmon.log /var/log/ipad1-session.log /var/log/ipad1-xsession.log /var/log/tint2.log /var/log/onboard.log

# Silence pr_err button logs on fbcon so they don't draw over Xorg
echo "1 4 1 7" > /proc/sys/kernel/printk 2>/dev/null || true

# Start udev: Xorg needs its database/input tags and hotplug support
/sbin/udevd --daemon
udevadm trigger --action=add --type=subsystems
udevadm trigger --action=add --type=devices
udevadm settle --timeout=15

# USB/input/hotplug monitor (kernel messages + devices + X input list)
/bin/sh /usr/local/bin/ipad1-usbmon.sh >/dev/null 2>&1 &

exit 0
