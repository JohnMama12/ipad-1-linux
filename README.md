# iPad 1 (1st Gen, `iPad1,1` / `k48ap`) — Linux 6.17 Boot Guide

> **Safety Disclaimer:** This project runs **100% from RAM** (via DFU) and uses a **USB flash drive** (via the Apple Camera Connection Kit) for the Linux root filesystem. It **does NOT write to NAND or NOR**, **does NOT modify iOS files**, and leaves your installed iOS completely intact. Simply rebooting the iPad returns it to stock iOS.

---

## Overview

This repository contains the clean userspace desktop layer, GPIO button driver, and Openbox configuration for booting **Linux 6.17** with an **Alpine Linux** rootfs (Openbox, PCManFM, tint2, custom button daemon, wallpaper/metrics daemon) on a first-generation iPad (`iPad1,1`, Apple A4 / S5L8930, 256 MB RAM).

- **Boot chain:** Manual DFU → `loadibec` (limera1n) → OpeniBoot (RAM) → `payload_jump.bin` → Linux 6.17 `zImage` (appended `k48` DTB) → USB ext4 rootfs (`/dev/sda1`) → Xorg + Openbox
- **No touch driver** is included in this repository. Use the physical buttons or a USB mouse/keyboard (via the Camera Connection Kit).

---

## What You Need

1. **Hardware**
   - First-generation iPad (`iPad1,1` / `k48ap`)
   - 30-pin Dock Connector USB cable (for DFU boot from host PC)
   - Apple 30-pin **Camera Connection Kit** (USB adapter)
   - USB flash drive formatted `ext4` with label `ipad1-rootfs` containing the Alpine ARMv7 rootfs
   - Linux host PC (x86_64 or similar) with `libusb` / `lsusb` and `sudo` access

2. **Host-side boot tools (obtained/built from their upstream repos)**
   - **`loadibec`** (`libpois0n` / limera1n) — places OpeniBoot in RAM over DFU
   - **`iBSS.k48ap`** — proprietary Apple bootloader from the iPad 1G IPSW (**not included here**; supply it yourself or let `loadibec` fetch it)
   - **`ipad_1g_openiboot.bin`** — OpeniBoot 0.3 for iPad 1G (GPL-3.0, e.g., commit `866562f`)
   - **`oibc`** — OpeniBoot USB ACM console client

3. **Kernel & trampoline binaries**
   - **`zImage-k48-6.17`** — Linux 6.17 ARMv7 `zImage` with appended `k48` DTB and `gpio-s5l8930` driver (`GPL-2.0-only`)
   - **`payload_jump.bin`** — 48-byte RAM jump trampoline placed at `0x44000000`

---

## Step-by-Step Boot Instructions

### 1. Prepare the USB Rootfs Flash Drive
Format a single `ext4` partition labeled `ipad1-rootfs` on your flash drive and populate it with the Alpine ARMv7 rootfs plus the built files from `desktop-work/`:
- Build `ipad1-buttond` and `ipad1-desktopd` using `desktop-work/Dockerfile` and `desktop-work/build.sh` (install to `/usr/local/bin/`).
- Copy the Openbox/PCManFM/tint2 configs and `wallpaper.png` from `desktop-work/` into their target paths (`/root/.config/openbox/`, `/root/.config/pcmanfm/default/`, `/root/.config/tint2/`, `/usr/share/ipad1/wallpaper.png`, `/etc/profile.d/ipad1-startx.sh`, `/usr/local/bin/ipad1-sysinit.sh`).
- **Alpine 3.25 note:** `gdk-pixbuf 2.44.8` compiles `glycin` (`bwrap`) directly into `libgdk_pixbuf-2.0.so.0`, which fails to render PNG wallpapers/icons on low-RAM ARMv7. Use `gdk-pixbuf 2.42.12` from `alpine:3.22` (pure C PNG/JPEG loaders) so `pcmanfm --desktop` renders both the wallpaper and icons properly.
- **Console printk note:** `ipad1-sysinit.sh` and `ipad1-startx.sh` run `echo "1 4 1 7" > /proc/sys/kernel/printk` so kernel `pr_err` button logs do not overwrite Xorg's framebuffer.
- Run `sync` and cleanly unmount the flash drive before unplugging it.

### 2. Enter DFU Mode on the iPad
See [`docs/DFU_INSTRUCTIONS.md`](docs/DFU_INSTRUCTIONS.md) for detailed timing. In short:
1. Connect the iPad to the Linux host PC via the 30-pin cable.
2. Hold **Power + Home** for ~10 seconds (screen turns off).
3. Release **Power**, keep holding **Home** for ~10 more seconds.
4. Confirm the host sees DFU mode (`05ac:1227`) via `lsusb`.

### 3. Load OpeniBoot into RAM
```bash
sudo ./loadibec ./ipad_1g_openiboot.bin
```
Wait until the iPad re-enumerates on USB as OpeniBoot ACM (`0525:1280`).

### 4. Upload and Boot Linux 6.17
Connect via `oibc`, upload the kernel and trampoline into RAM, verify the `zImage` magic (`0x016f2818`), and jump via `bootmem`:
```text
!./zImage-k48-6.17@0x44100000
md 0x44100024 4
!./payload_jump.bin@0x44000000
md 0x44000000 4
bootmem 0x44000000 3593 console=tty0 fbcon=map:0 loglevel=8 panic=0 root=/dev/sda1 rootwait rootfstype=ext4
```
(No NAND or NOR writes occur — everything is executed from RAM.)

### 5. Attach the USB Flash Drive
Unplug the host PC cable and plug the `ipad1-rootfs` flash drive into the iPad using the **Camera Connection Kit**. The kernel waits for `/dev/sda1`, mounts the Alpine rootfs, starts Xorg, and launches Openbox.

---

## Physical Button Controls in Openbox (`ipad1-buttond`)

| Button | Action |
|---|---|
| **Home (single tap)** | Open Openbox root menu (`Super+space`) / close menu (`Escape`) |
| **Home (double tap)** | Launch `lxterminal` |
| **Volume Up** | Menu: `Up` · App: `Shift+Tab` |
| **Volume Down** | Menu: `Down` · App: `Tab` |
| **Power (short press)** | `Return` / Enter |
| **Power (long hold)** | Ignored |

---

## Repository Contents & Licensing

- **`btn-work/gpio-s5l8930.c`** — `GPL-2.0-only` (Linux kernel GPIO button driver for S5L8930).
- **`desktop-work/`** — `MIT` (`ipad1-buttond.c`, `ipad1-desktopd.c`, Openbox/PCManFM/tint2 configs, startup scripts, wallpaper).
- **External / upstream components (not bundled here):**
  - Linux 6.17 kernel (`GPL-2.0-only`)
  - OpeniBoot (`GPL-3.0` — kept strictly separate from the kernel)
  - Alpine Linux userspace packages (see Alpine mirrors / aports for corresponding sources)
  - Apple `iBSS.k48ap` / IPSW firmware (proprietary — **never distributed** in this repo)

---

## Returning to iOS

Since nothing is written to NAND or NOR, simply hold **Power + Home** to force a reboot, and the iPad will boot straight back into stock iOS.
