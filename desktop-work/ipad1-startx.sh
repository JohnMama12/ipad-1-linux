# Start X automatically on tty1 after auto-login root shell starts.
if [ -z "$DISPLAY" ] && [ "$(tty 2>/dev/null)" = "/dev/tty1" ]; then
    # Private D-Bus session bus for PCManFM/libfm desktop, menus and apps.
    if [ -z "$DBUS_SESSION_BUS_ADDRESS" ]; then
        businfo=$(dbus-daemon --session --fork --print-address=1 --print-pid=1 2>/dev/null)
        DBUS_SESSION_BUS_ADDRESS=$(printf '%s\n' "$businfo" | sed -n '1p')
        DBUS_SESSION_BUS_PID=$(printf '%s\n' "$businfo" | sed -n '2p')
        export DBUS_SESSION_BUS_ADDRESS DBUS_SESSION_BUS_PID
        [ -n "$DBUS_SESSION_BUS_PID" ] && echo "$DBUS_SESSION_BUS_PID" > /run/ipad1-dbus.pid
    fi
    LOG=/var/log/ipad1-xsession.log
    {
        echo "=== startx $(date) HOME=$HOME USER=$USER DISPLAY=$DISPLAY XDG_RUNTIME_DIR=$XDG_RUNTIME_DIR DBUS=$DBUS_SESSION_BUS_ADDRESS ==="
        echo "--- /dev/input ---"
        ls -la /dev/input /dev/input/by-id /dev/input/by-path 2>&1
        echo "--- usb sysfs ---"
        for d in /sys/bus/usb/devices/*; do
            [ -e "$d/idVendor" ] || continue
            echo "$(basename "$d") id=$(cat "$d/idVendor" 2>/dev/null):$(cat "$d/idProduct" 2>/dev/null) speed=$(cat "$d/speed" 2>/dev/null) prod=$(cat "$d/product" 2>/dev/null)"
        done
        echo "--- dmesg tail ---"
        dmesg | tail -n 80
        echo "--- startx begin ---"
    } > "$LOG" 2>&1
    sync
    # Ensure kernel printk (e.g., gpio-s5l8930 button pr_err) cannot overwrite Xorg fb0
    echo "1 4 1 7" > /proc/sys/kernel/printk 2>/dev/null || true
    # Remove stale xauth locks (future-dated after hard power-off because RTC=1970)
    rm -f /root/.Xauthority /root/.Xauthority-* /root/.serverauth.* /root/.ICEauthority* \
          /tmp/.X*-lock /tmp/.X11-unix/X* 2>/dev/null
    startx >> "$LOG" 2>&1
    rc=$?
    echo "=== startx exited rc=$rc $(date) ===" >> "$LOG"
    sync
fi
