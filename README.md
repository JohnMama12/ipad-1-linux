# iPad 1 Linux (Linux 6.17 on `iPad1,1` / `k48ap`)

AI assistance notice
---
This project was created entirely with the use of various AI tools including, OpenCode, Github Copilot, Antigravity and Codex. 

> **Important Notice:**
> - This project **does NOT touch NAND/NOR** and **does NOT modify any iOS files**. Everything boots from RAM via DFU and runs from an external USB flash drive. Simply rebooting the iPad returns it to stock iOS.
> - **No iOS firmware files are needed**, and **none are included** in this repository.

---

## 1. What It Is & How It Works

This project boots **Linux 6.17** with an **Alpine Linux** desktop environment on a first-generation iPad (`iPad1,1`, Apple A4 / S5L8930 SoC, single-core Cortex-A8, 256 MB RAM).

- It uses a **custom-patched OpeniBoot** (not a 1:1 copy of the original OpeniBoot codebase) loaded purely into RAM via **pwned DFU** mode.
- The boot process is **tethered** (a host computer is required on every boot). There are **no plans to make it untethered** yet.
- Once booted, the root filesystem lives persistently on a **USB flash drive** connected through the Apple 30-pin **Camera Connection Kit**. (Persistent storage works, though the device should **not** be treated as a fully usable everyday computer.)

### Boot Flow

```mermaid
flowchart LR
    A["DFU Mode"] --> B["pwnDFU<br/>(limera1n / loadibec)"]
    B --> C["Custom Patched<br/>OpeniBoot (RAM)"]
    C --> D["Linux 6.17 Kernel<br/>(zImage + k48 DTB)"]
    D --> E["USB Rootfs<br/>(ext4 on /dev/sda1)"]
    E --> F["Boot to Desktop<br/>(Xorg + Openbox)"]
```

### Rootfs & Included Software

- **Base OS:** **Alpine Linux `3.25.1`** (`armhf` / ARMv7, `musl`).
  - *Note:* `gdk-pixbuf` is pinned to `2.42.12` (from Alpine `3.22`) so PNG wallpapers and desktop icons decode directly in C instead of through Alpine 3.25's sandboxed `glycin` loader, which struggles on the iPad's low-RAM single-core kernel.
- **Window Manager & Desktop Setup:**
  - `xorg-server` (`fbdev` driver, 1024×768 CPU-only framebuffer)
  - `openbox` (window manager with custom `rc.xml`, `menu.xml`, and `autostart`)
  - `pcmanfm --desktop` (desktop icons: `Home`, `Readme.txt`, `Trash`, plus file manager)
  - `tint2` (bottom taskbar with Start button, launchers, and clock)
  - `ipad1-desktopd` (custom MIT-licensed daemon that renders the `Think Linux.` wallpaper and a live top-right system metrics overlay)
  - `ipad1-buttond` (custom MIT-licensed daemon that maps physical iPad buttons to Openbox/app controls)
- **Included Apps & Utilities:** `lxterminal`, `netsurf` (web browser), `onboard` (on-screen keyboard), `nano`, `gnuchess`, `dbus`, `busybox`.

---

## 2. Desktop Preview (QEMU Screenshots)

> *Note: The screenshots below were captured from **QEMU** during development. The desktop on a real iPad 1 looks nearly identical (the metrics panel will reflect the iPad's 1 CPU / ~222 MB RAM).*

| Desktop (Wallpaper, Icons, Metrics, Taskbar) | File Manager (`pcmanfm`) |
|---|---|
| ![QEMU Desktop](docs/images/qemu-desktop.png) | ![QEMU File Manager](docs/images/qemu-file-manager.png) |

---

## 3. What Works & What Doesn't

### Working
- **CPU-only framebuffer (`1024×768`)** and full Xorg + Openbox desktop (icons, wallpaper, taskbar, live metrics).
- **Partial PMU support** — enough to enable **USB OTG host mode** power (`VLDO_6`) so the Camera Connection Kit and flash drive work.
- **USB flash drive rootfs** (persistent `ext4` storage on `/dev/sda1`).
- **USB mouse and keyboard** — a **USB hub** (ideally a **powered USB hub**) is required because the Camera Connection Kit only has **one** USB port, which is already occupied by the rootfs flash drive.
- **Physical buttons:** **Power**, **Home**, **Volume Up**, and **Volume Down** are confirmed working. *(They are wired directly to the S5L8930 SoC GPIO block `GPIO0`–`GPIO4`, so the **PMU is not required** for the buttons.)*
- **USB RNDIS networking (supported, disabled by default):** The kernel builds `CONFIG_USB_DWC2_DUAL_ROLE=y` with `CONFIG_USB_ETH=m` and `CONFIG_USB_ETH_RNDIS=y`. On a normal desktop boot, **RNDIS is disabled** because the single USB port stays in **host mode** for the Camera Connection Kit flash drive. In the initramfs shell, switching roles via `usb-role device` loads `g_ether` for RNDIS / internet sharing (note: you cannot use the USB flash drive and RNDIS at the same time on the single port).

### Not Working
- **Touchscreen** — *intentionally excluded from this repo.* Due to hardware quirks, prior attempts tried loading firmware files, but the touch controller chip refused them, so touch work was left out of this repository.
- **GPU (PowerVR SGX535)** — not supported; graphics run purely on the CPU framebuffer.
- **Wi-Fi** — not working.
- **Bluetooth** — not working.
- **Ambient light sensor** — not working.
- **Battery indicator / sensing** — not working.
  - **Charge your iPad fully before booting.** Linux cannot read battery percentage yet and may fully deplete the battery during use.
- **No charging while booted to desktop** — a major hardware limitation: the iPad **cannot be charged while the Camera Connection Kit is plugged in**.
- **No graceful USB removal/reinsertion** — if the main rootfs flash drive is unplugged while Linux is running, the iPad will **not** cleanly recover and will likely require a full reboot.
- **Tethered boot only** — must be booted from a host computer over DFU every time; no plans for untethered boot yet.

---

## 4. How to Boot It

### Step 1: Dependencies Not Included in This Repo
You will need:
- A first-generation iPad (`iPad1,1`), **fully charged**
- A 30-pin Dock Connector USB cable and a Linux host PC (with `lsusb`, `sudo`, and Python/`paramiko` if using a remote runner)
- An Apple 30-pin **Camera Connection Kit** (**required** to boot to the desktop — without it, the iPad will stay stuck waiting on the Linux kernel console)
- A USB flash drive (and optionally a **powered USB hub** if you also want to connect a USB mouse/keyboard)
- Host-side pwnDFU / OpeniBoot client tools (`loadibec`, `oibc`) built from their upstream repos

### Step 2: Download the Release Files
Download the included **OpeniBoot binary** (`ipad_1g_openiboot.bin`), **Linux 6.17 kernel** (`zImage-k48-6.17` + `payload_jump.bin`), and **rootfs image/archive**.

### Step 3: Prepare the Flash Drive
Write the downloaded rootfs to your USB flash drive as an `ext4` partition labeled `ipad1-rootfs`.

### Step 4: Enter DFU Mode & Run the Handoff Script
1. Connect the iPad to your Linux host PC with the 30-pin cable.
2. Put the iPad into **DFU mode**:
   - Press and hold **Power + Home** for **10 seconds**.
   - Release **Power**, and keep holding **Home** for another **10 seconds**.
   - Verify with `lsusb` that the host sees DFU mode (`05ac:1227`).
   - *Troubleshooting:* If the screen fails to show a white screen after a few seconds or suddenly starts booting normally (**Apple logo**), press and hold **Power + Home** until the screen powers off completely (it may take a couple of tries if the Apple logo keeps appearing). Wait a couple of seconds, then try entering DFU mode again.
3. Run the handoff script on your host PC. It will exploit DFU, load the custom patched OpeniBoot into RAM, upload `zImage-k48-6.17` and `payload_jump.bin`, and jump into Linux.
4. You will know **Linux has started booting** as soon as a **colored bar screen** appears right after OpeniBoot.

### Step 5: Plug In the Camera Connection Kit & Boot to Desktop
1. Once you see the **Linux console with Tux in the upper-left corner**, unplug the host cable and plug in the **Camera Connection Kit** with the rootfs USB flash drive inserted.
   - *(Note: The kernel uses `rootwait`, so it actually waits **indefinitely** for `/dev/sda1` rather than timing out at 60 seconds — plugging it in promptly simply gets you to the desktop faster.)*
   - *Generic adapters:* If you are using a generic 2-in-1 Camera Connection Kit / SD card reader adapter, make sure the physical switch is flicked to **USB**.
2. Wait a few seconds for the rootfs to mount and start Xorg/Openbox. The desktop will appear with the wallpaper, taskbar, metrics overlay, and desktop icons.
3. **Performance note:** The first-generation iPad is slow (single-core Cortex-A8, 256 MB RAM, USB 2.0 flash drive). Launching apps and opening menus may take longer than usual.

### Navigating with Physical Buttons (No Keyboard/Mouse)
| Button | Action |
|---|---|
| **Home (single tap)** | Open Openbox root menu (`Super+space`) / close menu (`Escape`) |
| **Home (double tap)** | Launch `lxterminal` |
| **Volume Up** | Menu: `Up` · App: `Shift+Tab` |
| **Volume Down** | Menu: `Down` · App: `Tab` |
| **Power (short press)** | `Return` / Enter |
| **Power (long hold)** | Ignored |

---

## 5. Returning to iOS

Because nothing is written to NAND/NOR and no iOS files are modified, simply hold **Power + Home** to force a reboot and the iPad will boot straight back into stock iOS.

---

## 6. Licensing

- **`btn-work/gpio-s5l8930.c`:** `GPL-2.0-only` (based on S5L8930 register maps; no GPL-3.0 code copied).
- **`desktop-work/ipad1-buttond.c` & `desktop-work/ipad1-desktopd.c`:** `MIT`.
- **External components:** Linux 6.17 (`GPL-2.0-only`), custom OpeniBoot (`GPL-3.0`, kept separate from the kernel), Alpine Linux packages (see Alpine mirrors for corresponding sources).
