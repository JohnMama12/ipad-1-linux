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

- The kernel is built from the upstream **Linux 6.17** port in [`archeYR/linux`](https://github.com/archeYR/linux), branch **`apple-n90`**, commit [`8e79d535d2068ae9b9475d2e6850a6edd67fad5b`](https://github.com/archeYR/linux/commit/8e79d535d2068ae9b9475d2e6850a6edd67fad5b) (*"Add kernel config for S5L8930"* by Adam Slabon), on top of Linux `6.17-rc1`. That tree adds initial Apple A4/S5L8930 support for iPhone 4 and iPad; this project adds iPad 1 (`k48`) device-tree, platform/clock-gate, GPIO and PMU/USB/PHY patches on top of it. The non-touch patch, config, initramfs init and embedded-module sources are under [`kernel/`](kernel/), and the full patched build tree actually used for `zImage-k48-6.17` is hosted next to the release binary as `kernel-6.17-ipad1g-full-tree.tar.gz`. Experimental Zephyr-2/BCM5974/Cascadia touch code present in that build tree was not linked into the shipped kernel or included in the rootfs/initramfs. See [Credits & Licensing](#6-credits--licensing).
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
- **Touchscreen** — not functional. Due to hardware quirks, prior attempts tried loading firmware files, but the touch controller chip refused them, so the experimental touch work was not linked into the shipped kernel or included in the release rootfs/initramfs. The repository's `kernel/` patch omits it, while the full kernel build-tree corresponding-source tarball retains the unused touch/SPI driver sources and config options for completeness. OpeniBoot also retains its compiled-in `touchprobe` diagnostic command (see [Credits & Licensing](#6-credits--licensing)).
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

### Step 1: Host Tools & Dependencies (Not Included in This Repo)

You will need:
- A first-generation iPad (`iPad1,1`), **fully charged**
- A 30-pin Dock Connector USB cable and a Linux host PC (with `lsusb`, `sudo`, and Python 3 for the optional handoff script)
- An Apple 30-pin **Camera Connection Kit** (**required** to boot to the desktop — without it, the iPad will stay stuck waiting on the Linux kernel console)
- A USB flash drive (and optionally a **powered USB hub** if you also want to connect a USB mouse/keyboard)
- **Two host-side tools built from their upstream GitHub repositories:**
  1. **Syringe `loadibec`** — the pwnDFU loader from [`iDroid-Project/syringe`](https://github.com/iDroid-Project/syringe) (GPL-3.0-or-later, a fork of `ricky26/syringe`). The iPad 1 is an A4/S5L8930 device and needs **limera1n** (not checkm8/`ipwndfu`). `loadibec` detects the DFU device, injects limera1n, uploads the matching iBSS, loads `ipad_1g_openiboot.bin`, and jumps to it.
  2. **OiBC `oibc`** — the OpeniBoot console client from [`iDroid-Project/OiBC`](https://github.com/iDroid-Project/OiBC) (GPL-3.0-or-later per source headers). After OpeniBoot is running and enumerates as `0525:1280`, `oibc` uploads `zImage-k48-6.17` to `0x44100000` and `payload_jump.bin` to `0x44000000`, then issues the `bootmem` boot command.

> **Prebuilt binaries:** Upstream Syringe and OiBC publish **no GitHub Releases and no prebuilt Linux binaries**, so build them from source with the commands below. The only prebuilt `loadibec` in the upstream iDroid repositories is a **macOS x86_64 Mach-O** binary in `iDroid-Project/OSX-OpeniBoot-Tools-Installer` (`usr/local/bin/loadibec`), which cannot run on a Linux host. (`LukeZGD/primepwn` does publish prebuilt Linux binaries in GitHub Releases, but it is a separate limera1n/SHAtter pwn utility, not a drop-in replacement for Syringe's `loadibec` + OiBC `oibc` workflow.)

**Build the host tools on Debian/Ubuntu:**
```sh
sudo apt update
sudo apt install -y git build-essential binutils-arm-none-eabi \
  libusb-1.0-0-dev libcurl4-openssl-dev zlib1g-dev libreadline-dev

# 1. Syringe's loadibec
git clone https://github.com/iDroid-Project/syringe.git
cd syringe
make -C syringe ARMAS=arm-none-eabi-as ARMOBJCOPY=arm-none-eabi-objcopy CFLAGS=-std=gnu11
make -C utilities loadibec ARMAS=arm-none-eabi-as ARMOBJCOPY=arm-none-eabi-objcopy CFLAGS=-std=gnu11
# Built: ./utilities/loadibec
cd ..

# 2. OiBC's oibc
git clone https://github.com/iDroid-Project/OiBC.git
cd OiBC
# Two small fixes needed with current GCC:
sed -i 's/^CFLAGS += -DHAVE_GETEUID/CFLAGS += -DHAVE_GETEUID -D_GNU_SOURCE/' Makefile
sed -i '/#include <readline\/readline.h>/a #include <readline/history.h>' oibc.c
make
# Built: ./oibc
cd ..
```

### Step 2: Download the Release Files
Download the assets from the repository's **GitHub Releases** page:
- `ipad_1g_openiboot.bin` — custom patched OpeniBoot (derived from `iDroid-Project/openiBoot`, GPL-3.0) loaded by `loadibec`
- `zImage-k48-6.17` — Linux 6.17 kernel built from the upstream [`archeYR/linux`](https://github.com/archeYR/linux) `apple-n90` tree (commit `8e79d535d2068ae9b9475d2e6850a6edd67fad5b`) plus this project's iPad 1 patches, with the `k48` DTB appended; uploaded by `oibc` to `0x44100000` (low alias `0x04100000`)
- `payload_jump.bin` — 48-byte OpeniBoot handoff trampoline; uploaded by `oibc` to `0x44000000`. It paints the framebuffer magenta and jumps to `zImage` at `0x04100000`. It is **not** part of pwnDFU and **not** part of the kernel.
*Note:*
- `ipad1-rootfs-alpine325.tar.gz` — Alpine 3.25.1 root filesystem archive (ships license texts under `/usr/share/licenses/ipad1/` and the project PNG loader)
- `rootfs-corresponding-sources.tar.gz` — exact corresponding sources for all GPL/LGPL rootfs packages, APKBUILDs/patches, gdk-pixbuf 2.42.12 sources, and project rootfs sources (including `desktop-work/libpixbufloader-png.c` and `desktop-work/build_png_loader.sh`)
- `kernel-6.17-ipad1g-full-tree.tar.gz` — complete patched Linux 6.17 kernel source tree actually used to build `zImage-k48-6.17`, including the exact build `.config`, untracked driver/firmware sources, and `IPAD1G-BUILD-NOTES.txt`
- `initramfs-corresponding-sources.tar.gz` — exact BusyBox 1.38.0-r13 source/config/patches, musl 1.2.6-r7, module sources, and initramfs assembly script for the initramfs embedded in `zImage-k48-6.17`
- `openiboot-ipad1.patch` / `openiboot-ipad1-patched-tree.tar.gz` — full OpeniBoot diff and patched tree with build scripts, dated modification notice, and bundled xpwn source for rebuilding `mk8900image` host libraries (the prebuilt `libxpwn.a`/`libcommon.a` archives are omitted and documented)
- `LICENSE.*.txt` — GPL-2.0, GPL-3.0, LGPL-2.1, LGPL-3.0 and MIT license texts
- `SHA256SUMS.txt` — SHA-256 checksums for the release files

### Step 3: Prepare the Flash Drive
Write the downloaded rootfs to your USB flash drive as an `ext4` partition labeled `ipad1-rootfs`:
```sh
# 1. List drives and find your flash drive
lsblk -o NAME,SIZE,MODEL,TRAN,MOUNTPOINTS

# 2. Replace sdX with your flash drive (whole disk, no number)
DISK=/dev/sdX

# 3. Check it's the right one (everything on it will be erased)
#    If any partitions are mounted, sudo umount them first
lsblk -o NAME,SIZE,MODEL,TRAN,MOUNTPOINTS "$DISK"

# 4. Wipe old signatures
sudo wipefs -a "$DISK"

# 5. Create one partition filling the drive
sudo parted -s "$DISK" mklabel msdos mkpart primary ext4 1MiB 100%

# 6. Reread the partition table
sudo partprobe "$DISK"
sudo udevadm settle

# 7. Format as ext4
sudo mkfs.ext4 -F -L ipad1-rootfs "${DISK}1"

# 8. Mount it
sudo mkdir -p /mnt/ipad1-rootfs
sudo mount "${DISK}1" /mnt/ipad1-rootfs

# 9. Confirm it's mounted (if this prints nothing, stop)
findmnt /mnt/ipad1-rootfs

# 10. Extract (add release/ before the filename if it's in that folder)
sudo tar --numeric-owner -xpf ipad1-rootfs-alpine325.tar.gz \
  -C /mnt/ipad1-rootfs

# 11. Flush writes and unmount
sync
sudo umount /mnt/ipad1-rootfs
```

### Step 4: Enter DFU Mode and Boot Linux with the Handoff Script
1. Connect the iPad to your Linux host PC with the 30-pin cable.
2. Put the iPad into **DFU mode**:
   - Press and hold **Power + Home** for **10 seconds**.
   - Release **Power**, and keep holding **Home** for another **10 seconds**.
   - Verify with `lsusb` that the host sees DFU mode (`05ac:1227`).
   - *Troubleshooting:* If the iPad starts booting normally (**Apple logo**) instead, press and hold **Power + Home** until the screen powers off completely (this may take a couple of tries). Wait a couple of seconds, then try entering DFU mode again.
3. From the directory containing the release files and the `syringe/` and `OiBC/` clones, run [`handoff_617_run.py`](handoff_617_run.py):
   ```sh
   sudo python3 handoff_617_run.py
   ```
   The script loads OpeniBoot, uploads the kernel and handoff trampoline, and boots Linux. The host needs internet access so `loadibec` can fetch the matching iBSS image from Apple's servers.

   If OpeniBoot is already running (`lsusb` shows `0525:1280`), skip DFU mode and run:
   ```sh
   sudo python3 handoff_617_run.py --use-running
   ```
   Use `--help` to override the `loadibec`, `oibc`, OpeniBoot, kernel, or payload paths.
4. You will know **Linux has started booting** when the framebuffer turns magenta and kernel console messages begin (the Linux console with Tux in the upper-left corner).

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

## 6. Credits & Licensing

### Upstream Linux 6.17 kernel implementation

The Linux 6.17 kernel in `zImage-k48-6.17` is **not** a from-scratch kernel port. It starts from the upstream **Linux 6.17** Apple A4/S5L8930 tree:

- **Repository:** [`archeYR/linux`](https://github.com/archeYR/linux)
- **Branch:** [`apple-n90`](https://github.com/archeYR/linux/tree/apple-n90)
- **Base commit:** [`8e79d535d2068ae9b9475d2e6850a6edd67fad5b`](https://github.com/archeYR/linux/commit/8e79d535d2068ae9b9475d2e6850a6edd67fad5b) — *"Add kernel config for S5L8930"* by **Adam Slabon** (`asaillen@protonmail.com`), built on Linux `6.17-rc1`.
- **Initial A4/S5L8930 support commit:** [`3356c4c71ef1583d2bba7e355b1e4dfaa39e19dd`](https://github.com/archeYR/linux/commit/3356c4c71ef1583d2bba7e355b1e4dfaa39e19dd) — *"Initial support for iPhone 4 and iPad"* by Adam Slabon, which credits [`scintill/linux`](https://github.com/scintill/linux) and [`freemyipod/linux`](https://github.com/freemyipod/linux) as its basis.
- **Kernel license:** `GPL-2.0-only` (Linux kernel source; userspace UAPI headers use `GPL-2.0-only WITH Linux-syscall-note`).

**Our modifications on top of that tree (also `GPL-2.0-only`):**

- `arch/arm/boot/dts/samsung/s5l8930-apple-k48.dts` — iPad 1 (`k48`) DTB, including the platform, GPIO/buttons, USB and hardware nodes present in the released DTB.
- `arch/arm/mach-s5l8930/mach-s5l8930.c` — iPad 1 platform/clock-gate initialization used by the released kernel.
- `drivers/gpio/gpio-s5l8930.c` and `drivers/gpio/{Kconfig,Makefile}` — iPad 1 GPIO/GPIOIC driver (`btn-work/gpio-s5l8930.c` in this repo is a copy of that driver).
- `drivers/phy/samsung/phy-s5l8702-usb2.c` and `drivers/usb/dwc2/{core.c,core.h,core_intr.c,drd.c,hcd.c,hcd_intr.c,params.c,platform.c}` — A4 USB PHY/DWC2 host/OTG and PMU `VLDO_6` power sequencing needed for the Camera Connection Kit and USB rootfs.
- Kernel configuration and build changes used to produce `zImage-k48-6.17` with the appended `k48` DTB.

**Corresponding source:**

- Hosted next to the release binary as `kernel-6.17-ipad1g-full-tree.tar.gz`: the complete patched Linux kernel source tree actually used to build `arch/arm/boot/zImage` (and the appended `s5l8930-apple-k48.dtb`). It is the exact working tree from the build host (base commit `8e79d535d2068ae9b9475d2e6850a6edd67fad5b`, build-tree HEAD `d17ac6194`, including the 16 uncommitted modified files and untracked sources `drivers/gpio/gpio-s5l8930.c`, `drivers/input/touchscreen/apple-z2.c`, `firmware/mtcal.bin`, `firmware/multitouch/K48.mtprops`), plus the exact build `.config` and `IPAD1G-BUILD-NOTES.txt` (build toolchain, commands and artifact hashes). Backup files and build outputs are excluded.
- [`kernel/linux-6.17-ipad1g.patch`](kernel/linux-6.17-ipad1g.patch) — the complete non-touch patch against upstream `8e79d535d2068ae9b9475d2e6850a6edd67fad5b` for the changes above.
- [`kernel/config-6.17-ipad1g`](kernel/config-6.17-ipad1g) — release kernel configuration (the build-host initramfs path is cleared; set `CONFIG_INITRAMFS_SOURCE` to your generated initramfs). The full tree tarball contains the exact build `.config` with the build-host path.
- [`kernel/initramfs-init`](kernel/initramfs-init) — the `/init` script embedded in the release `zImage`.
- [`kernel/pmu_i2c_probe/`](kernel/pmu_i2c_probe/) — GPL-2.0 source for the `pmu_i2c_probe.ko` module embedded in the release initramfs.
- [`kernel/README.md`](kernel/README.md) — build instructions and notes on the unused experimental touch sources retained in the full build tree.

**Experimental touch code and the full build tree:** the Zephyr-2 / BCM5974 / GRAPE touch stack does not appear in the repository's `kernel/` patch and was not linked into `zImage-k48-6.17`; the release initramfs contains only `gpio-s5l8930.ko` and `pmu_i2c_probe.ko`. However, because `kernel-6.17-ipad1g-full-tree.tar.gz` is the exact build tree used for the release, it retains the unused experimental sources and config options (`drivers/input/touchscreen/bcm5974-spi.c` with its device-specific calibration blob, `drivers/input/touchscreen/apple-z2.c` derived from Project-Cascadia, experimental touchscreen Kconfig/Makefile changes, `drivers/spi/spi-s5l8930.c`, `drivers/pinctrl/pinctrl-apple-gpio.c`, `firmware/mtcal.bin`, `firmware/multitouch/K48.mtprops`, `CONFIG_TOUCHSCREEN_APPLE_Z2=m` and `CONFIG_SPI_S5L8930=m`). Those modules were not linked into `vmlinux`/`zImage` and are not distributed in the rootfs or embedded initramfs. The OpeniBoot source and release binary also include the compiled-in `plat-a4/touchprobe.c` diagnostic command.

### Third-party components and licenses

| Component | Upstream / author | License | How it is used / modified here |
|---|---|---|---|
| **Linux 6.17 kernel base** | [`archeYR/linux`](https://github.com/archeYR/linux) `apple-n90` @ `8e79d535d2` by Adam Slabon; based on Linux `6.17-rc1`, [`scintill/linux`](https://github.com/scintill/linux), [`freemyipod/linux`](https://github.com/freemyipod/linux) | `GPL-2.0-only` | **Modified** with the iPad 1 `k48` DTB, platform, GPIO and PMU/USB/PHY patches listed above; built into `zImage-k48-6.17`. The non-touch patch, config, initramfs init and embedded-module source are included under [`kernel/`](kernel/), and the complete patched build tree is hosted as `kernel-6.17-ipad1g-full-tree.tar.gz`. |
| **OpeniBoot** | [`iDroid-Project/openiBoot`](https://github.com/iDroid-Project/openiBoot) — David Wang (planetbeing) and contributors; upstream base commit `866562fdb1cfd019bcd77885c80fbf0af65d5c15` | `GPL-3.0` (upstream `LICENSE.txt`) | **Modified** for A4/S5L8930 RAM-only boot: build/ABI fixes, relocation and clock/MMU/framebuffer-handoff changes, USB ACM console, the `bootmem` command, and the compiled-in `touchprobe` diagnostic command. Release binary `ipad_1g_openiboot.bin` is built from the patched tree. |
| **xpwn (OpeniBoot `mk8900image` host libraries)** | [`planetbeing/xpwn`](https://github.com/planetbeing/xpwn) commit `20c32e5c12d1b22a9d55a59a0ff6267f539b77f4` | `GPL-3.0` (`LICENSE` in bundled source) | Upstream OpeniBoot shipped prebuilt 2010 `libxpwn.a`/`libcommon.a` host archives without source. Those six archives are removed from the patched-tree tarball; the needed xpwn source is bundled under `mk8900image/xpwn-source/` with `mk8900image/XPWN-BUILDING.txt` and `mk8900image/build_xpwn_libs.sh` to rebuild them. |
| **Syringe / `loadibec`** | [`iDroid-Project/syringe`](https://github.com/iDroid-Project/syringe), fork of `ricky26/syringe` / GreenPois0n Syringe — Chronic-Dev Team, Joshua Hill, Ricky Taylor and contributors | `GPL-3.0-or-later` (Syringe/`libpois0n` source headers); bundled `curl` is the curl license and bundled `zlib` is Zlib | Built separately by the user as a host tool from upstream; **no source modifications** by this project and not redistributed here. |
| **OiBC / `oibc`** | [`iDroid-Project/OiBC`](https://github.com/iDroid-Project/OiBC) — Yiduo Wang, Ricky Taylor, Liam McLoughlin; `loadibec.c` reverse engineering courtesy of c1de0x et al. of the iPhone Dev Team | `GPL-3.0-or-later` per `oibc.c` source header (repo has no separate `LICENSE` file; `loadibec.c` carries no license header) | Built separately by the user as a host client. **Modified only at build time** with the two documented fixes (`-D_GNU_SOURCE`, `<readline/history.h>`); not redistributed here. |
| **Project-Cascadia touch stack** | [`rzxvx/Project-Cascadia`](https://github.com/rzxvx/Project-Cascadia) — `apple-z2.c` copyright Corellium LLC, based on `surface3_spi.c` copyright Red Hat Inc.; `z2-boot.c` from Project-Cascadia | `GPL-2.0` (repo `LICENSE`; `apple-z2.c` GPL-2.0-compatible) | Used only during local experimental touch bring-up. Cascadia-derived touch source (`drivers/input/touchscreen/apple-z2.c`) is present in the full kernel build-tree corresponding-source tarball as unused source, but is excluded from the repository's `kernel/` patch, was not linked into the shipped `zImage`, and is not in the release rootfs/initramfs. |
| **Zephyr-2 / BCM5974 protocol references** | iPhone/iPad Linux ports by Yiduo Wang, Patrick Wildt, Ricky Taylor; openiBoot `plat-s5l8900/multitouch-z2.c` and `plat-a4/spi.c` | `GPL-2.0-only` / `GPL-3.0` respectively | Protocol, register and timing reference for the experimental touch work. The resulting touch drivers (`bcm5974-spi.c`, `apple-z2.c`, `spi-s5l8930.c`, `pinctrl-apple-gpio.c` changes) are excluded from the repository and from the non-touch kernel patch; they remain as unused sources in the full build-tree tarball, are not enabled in the shipped `zImage`, and are not in the rootfs/initramfs. |
| **Alpine Linux 3.25.1 rootfs** | [Alpine Linux](https://alpinelinux.org/) and Alpine package maintainers | Per-package licenses below (232 packages; `gdk-pixbuf` runtime overridden with `2.42.12` from Alpine 3.22) | Used as-is to build `ipad1-rootfs-alpine325.tar.gz`; custom desktop scripts/configs and daemons added (listed below). |

### Host-side build dependencies (not redistributed)

These are required to build or run the host-side tools and are not included in this repository or its releases:

| Component | License | Used for |
|---|---|---|
| `libusb` 1.0 | `LGPL-2.1-or-later` | USB access in `loadibec` and `oibc` |
| `libcurl` | curl license (MIT-like) | Syringe `loadibec` build |
| `zlib` | Zlib | Syringe `loadibec` build |
| GNU Readline | `GPL-3.0-or-later` | `oibc` interactive console |
| `binutils-arm-none-eabi` / GCC | `GPL-3.0-or-later` (GCC with GCC Runtime Library Exception) | Building Syringe/loadibec and the kernel |
| QEMU | `GPL-2.0` | Used only to capture the desktop screenshots in `docs/images/`; not distributed |

### Alpine Linux rootfs packages

These are the main user-visible components in `ipad1-rootfs-alpine325.tar.gz`. Licenses are taken from the rootfs APK database (`/lib/apk/db/installed`).

| Package | Version | License |
|---|---|---|
| `alpine-base` / `alpine-conf` / `alpine-keys` / `alpine-release` | 3.25.1-r0 / 3.23.0-r0 / 2.6-r0 / 3.25.1-r0 | `MIT` |
| `alpine-baselayout` | 3.8.0-r0 | `GPL-2.0-only` |
| `apk-tools` | 3.0.15-r0 | `GPL-2.0-only` |
| `openrc` | 0.64.3-r1 | `BSD-2-Clause` |
| `busybox` | 1.38.0-r13 | `GPL-2.0-only` |
| `musl` | 1.2.6-r7 | `MIT` |
| `eudev` | 3.2.15-r1 | `GPL-2.0-or-later` |
| `xorg-server` / `xf86-video-fbdev` / `xinit` / `xf86-input-evdev` | 21.1.26-r0 / 0.5.0-r6 / 1.4.4-r0 / 2.11.0-r0 | `MIT` |
| `openbox` | 3.6.1-r8 | `GPL-2.0-or-later` |
| `tint2` | 17.1.3-r1 | `GPL-2.0-only` |
| `onboard` | 1.4.4.5-r0 | `GPL-3.0-only` |
| `lxterminal` | 0.4.0-r2 | `GPL-2.0-or-later` |
| `pcmanfm` | 1.4.0-r0 | `GPL-2.0-or-later` |
| `arandr` | 0.1.11-r5 | `GPL-3.0-or-later` |
| `brightnessctl` | 0.5.1-r9 | `MIT` |
| `dbus` | 1.16.6-r0 | `AFL-2.1 OR GPL-2.0-or-later` |
| `netsurf` | 3.11-r1 | `GPL-2.0-or-later` |
| `nano` | 9.4-r0 | `GPL-3.0-or-later` |
| `gnuchess` | 6.3.0-r0 | `GPL-3.0-or-later` |
| `sudo` | 1.9.17_p2-r4 | `custom ISC` |
| `gdk-pixbuf` | 2.42.12 runtime files from Alpine 3.22 (3.25 package metadata: 2.44.8-r0) | `LGPL-2.1-or-later` |

> **Full Alpine package manifest:** the release rootfs contains 232 APK packages. The complete package/license list from `/lib/apk/db/installed` is included below. **Note:** Alpine's APK packages themselves omit per-package copyright/license files, so those per-package files are not present in `ipad1-rootfs-alpine325.tar.gz`; the rootfs tarball now ships the project-level license texts under `/usr/share/licenses/ipad1/` (`LICENSE.GPL-2.0.txt`, `LICENSE.GPL-3.0.txt`, `LICENSE.LGPL-2.1.txt`, `LICENSE.LGPL-3.0.txt`, `LICENSE.MIT.txt`). Exact corresponding sources for all GPL/LGPL packages are hosted next to the rootfs tarball as `rootfs-corresponding-sources.tar.gz` (see [Source availability](#source-availability-and-license-texts)); `scripts/build-rootfs.sh` documents the rootfs assembly and installs the license texts and custom PNG loader. The script replaces `gdk-pixbuf`'s runtime library/loaders with `2.42.12` from Alpine 3.22 to avoid the `glycin` loader on low-RAM hardware (license remains `LGPL-2.1-or-later`).

<details>
<summary><strong>Complete Alpine package manifest (232 packages)</strong></summary>

| Package | Version | License |
|---|---|---|
| `adwaita-fonts` | 51.0-r0 | GPL-3.0-or-later |
| `adwaita-fonts-mono` | 51.0-r0 | GPL-3.0-or-later |
| `adwaita-fonts-sans` | 51.0-r0 | GPL-3.0-or-later |
| `alpine-base` | 3.25.1-r0 | MIT |
| `alpine-baselayout` | 3.8.0-r0 | GPL-2.0-only |
| `alpine-baselayout-data` | 3.8.0-r0 | GPL-2.0-only |
| `alpine-conf` | 3.23.0-r0 | MIT |
| `alpine-keys` | 2.6-r0 | MIT |
| `alpine-release` | 3.25.1-r0 | MIT |
| `apk-tools` | 3.0.15-r0 | GPL-2.0-only |
| `arandr` | 0.1.11-r5 | GPL-3.0-or-later |
| `arandr-pyc` | 0.1.11-r5 | GPL-3.0-or-later |
| `at-spi2-core` | 2.62.2-r0 | LGPL-2.1-or-later |
| `at-spi2-core-libs` | 2.62.2-r0 | LGPL-2.1-or-later |
| `avahi-libs` | 0.9_rc5-r1 | LGPL-2.1-or-later |
| `bridge` | 1.5-r5 | GPL-2.0-or-later |
| `brightnessctl` | 0.5.1-r9 | MIT |
| `brightnessctl-openrc` | 0.5.1-r9 | MIT |
| `brightnessctl-udev` | 0.5.1-r9 | MIT |
| `brotli-libs` | 1.2.1-r0 | MIT |
| `bubblewrap` | 0.13.1-r1 | LGPL-2.1-or-later |
| `busybox` | 1.38.0-r13 | GPL-2.0-only |
| `busybox-binsh` | 1.38.0-r13 | GPL-2.0-only |
| `busybox-mdev-openrc` | 1.38.0-r13 | GPL-2.0-only |
| `busybox-openrc` | 1.38.0-r13 | GPL-2.0-only |
| `busybox-suid` | 1.38.0-r13 | GPL-2.0-only |
| `c-ares` | 1.34.9-r0 | MIT |
| `ca-certificates-bundle` | 20261020-r0 | MPL-2.0 AND MIT |
| `cairo` | 1.18.4-r1 | LGPL-2.1-or-later OR MPL-1.1 |
| `cairo-gobject` | 1.18.4-r1 | LGPL-2.1-or-later OR MPL-1.1 |
| `cups-libs` | 2.4.21-r0 | Apache-2.0 |
| `dbus` | 1.16.6-r0 | AFL-2.1 OR GPL-2.0-or-later |
| `dbus-daemon-launch-helper` | 1.16.6-r0 | AFL-2.1 OR GPL-2.0-or-later |
| `dbus-libs` | 1.16.6-r0 | AFL-2.1 OR GPL-2.0-or-later |
| `dbus-openrc` | 1.16.6-r0 | AFL-2.1 OR GPL-2.0-or-later |
| `dconf` | 51.0-r0 | LGPL-2.1-or-later |
| `encodings` | 1.1.0-r0 | Public Domain |
| `eudev` | 3.2.15-r1 | GPL-2.0-or-later |
| `eudev-libs` | 3.2.15-r1 | GPL-2.0-or-later |
| `eudev-openrc` | 3.2.15-r1 | GPL-2.0-or-later |
| `font-alias` | 1.0.6-r0 | custom |
| `font-cursor-misc` | 1.0.4-r1 | Public Domain |
| `font-misc-misc` | 1.1.3-r1 | Public Domain |
| `fontconfig` | 2.18.4-r0 | MIT |
| `freetype` | 2.14.3-r0 | FTL OR GPL-2.0-or-later |
| `fribidi` | 1.0.18-r1 | LGPL-2.1-or-later |
| `gdk-pixbuf` | 2.44.8-r0 | LGPL-2.1-or-later |
| `giflib` | 6.1.3-r0 | MIT |
| `glib` | 2.90.2-r0 | LGPL-2.1-or-later |
| `glycin-image-rs` | 2.2.6-r0 | MPL-2.0 OR LGPL-2.0-or-later |
| `glycin-svg` | 2.2.6-r0 | MPL-2.0 OR LGPL-2.0-or-later |
| `gmp` | 6.3.0-r4 | LGPL-3.0-or-later OR GPL-2.0-or-later |
| `gnuchess` | 6.3.0-r0 | GPL-3.0-or-later |
| `gnutls` | 3.8.14-r0 | LGPL-2.1-or-later |
| `gobject-introspection` | 1.86.0-r2 | LGPL-2.0-or-later AND GPL-2.0-or-later AND MIT |
| `graphite2` | 1.3.15-r0 | LGPL-2.1-or-later OR MPL-1.1 |
| `gsettings-desktop-schemas` | 51.0-r0 | LGPL-2.0-or-later |
| `gtk+3.0` | 3.24.52-r0 | LGPL-2.1-or-later |
| `harfbuzz` | 15.1.0-r0 | MIT |
| `hunspell` | 1.7.3-r0 | GPL-2.0-or-later OR LGPL-2.1-or-later OR MPL-1.1 |
| `hwdata-pci` | 0.413-r0 | GPL-2.0-or-later OR XFree86-1.1 |
| `icu-data-en` | 78.3-r0 | ICU |
| `icu-libs` | 78.3-r0 | ICU |
| `ifupdown-ng` | 0.13.0-r0 | ISC |
| `imlib2` | 1.12.6-r0 | Imlib2 |
| `iso-codes` | 4.20.1-r0 | LGPL-2.1-or-later |
| `kmod-libs` | 34.4-r0 | LGPL-2.1-or-later |
| `libapk` | 3.0.15-r0 | GPL-2.0-only |
| `libatk-1.0` | 2.62.2-r0 | LGPL-2.1-or-later |
| `libatk-bridge-2.0` | 2.62.2-r0 | LGPL-2.1-or-later |
| `libblkid` | 2.42.4-r3 | LGPL-2.1-or-later |
| `libbsd` | 0.12.2-r0 | BSD-3-Clause |
| `libbz2` | 1.0.8-r6 | bzip2-1.0.6 |
| `libcanberra` | 0.30-r12 | LGPL-2.1-or-later |
| `libcap2` | 2.78-r1 | BSD-3-Clause OR GPL-2.0-only |
| `libcrypto3` | 3.5.10-r0 | Apache-2.0 |
| `libcurl` | 8.24.0-r0 | curl |
| `libdav1d` | 1.5.5-r0 | BSD-2-Clause |
| `libde265` | 1.1.3-r0 | LGPL-3.0-or-later |
| `libdrm` | 2.4.134-r0 | MIT |
| `libeconf` | 0.8.8-r0 | MIT |
| `libelf` | 0.195-r0 | GPL-3.0-or-later AND ( GPL-2.0-or-later OR LGPL-3.0-or-later ) |
| `libepoxy` | 1.5.10-r1 | MIT |
| `libevdev` | 1.13.6-r0 | MIT |
| `libexif` | 0.6.26-r0 | LGPL-2.0-or-later |
| `libexpat` | 2.11.0-r0 | MIT |
| `libffi` | 3.8.3-r0 | MIT |
| `libfm` | 1.4.0-r1 | GPL-2.0-or-later |
| `libfm-extra` | 1.3.2-r1 | GPL-2.0-or-later |
| `libfontenc` | 1.1.10-r0 | MIT |
| `libgcc` | 15.2.0-r9 | GPL-2.0-or-later AND LGPL-2.1-or-later |
| `libglycin` | 2.2.6-r0 | MPL-2.0 OR LGPL-2.0-or-later |
| `libheif` | 1.23.7-r0 | LGPL-3.0-or-later |
| `libheif-dav1d` | 1.23.7-r0 | LGPL-3.0-or-later |
| `libheif-jpeg` | 1.23.7-r0 | LGPL-3.0-or-later |
| `libheif-libde265` | 1.23.7-r0 | LGPL-3.0-or-later |
| `libhunspell` | 1.7.3-r0 | GPL-2.0-or-later OR LGPL-2.1-or-later OR MPL-1.1 |
| `libice` | 1.1.2-r0 | X11 |
| `libid3tag` | 0.16.4-r0 | GPL-2.0-or-later |
| `libidn2` | 2.3.8-r0 | GPL-2.0-or-later OR LGPL-3.0-or-later |
| `libintl` | 1.0-r0 | LGPL-2.1-or-later |
| `libjpeg-turbo` | 3.1.3-r0 | BSD-3-Clause AND IJG AND Zlib |
| `libltdl` | 2.6.2-r1 | LGPL-2.0-or-later AND GPL-2.0-or-later |
| `libmd` | 1.3.0-r0 | BSD-3-Clause AND BSD-2-Clause AND ISC AND Beerware AND Public Domain |
| `libmount` | 2.42.4-r3 | LGPL-2.1-or-later |
| `libncursesw` | 6.6_p20261114-r0 | X11 |
| `libogg` | 1.3.6-r0 | BSD-3-Clause |
| `libpanelw` | 6.6_p20261114-r0 | X11 |
| `libpciaccess` | 0.19-r0 | X11 |
| `libpng` | 1.6.59-r0 | Libpng |
| `libpsl` | 0.21.5-r3 | MIT |
| `librsvg` | 2.63.4-r0 | LGPL-2.1-or-later |
| `libseccomp` | 2.6.2-r0 | LGPL-2.1-or-later |
| `libsharpyuv` | 1.6.0-r0 | BSD-3-Clause |
| `libsm` | 1.2.6-r0 | MIT |
| `libssl3` | 3.5.10-r0 | Apache-2.0 |
| `libstdc++` | 15.2.0-r9 | GPL-2.0-or-later AND LGPL-2.1-or-later |
| `libtasn1` | 4.21.0-r1 | LGPL-2.1-or-later |
| `libunistring` | 1.4.2-r0 | GPL-2.0-or-later OR LGPL-3.0-or-later |
| `libuuid` | 2.42.4-r3 | BSD-3-Clause |
| `libvorbis` | 1.3.7-r2 | BSD-3-Clause |
| `libwebp` | 1.6.0-r0 | BSD-3-Clause |
| `libwebpdemux` | 1.6.0-r0 | BSD-3-Clause |
| `libx11` | 1.8.14-r0 | X11 |
| `libxau` | 1.0.12-r0 | MIT |
| `libxcb` | 1.17.0-r2 | MIT |
| `libxcomposite` | 0.4.7-r0 | MIT |
| `libxcursor` | 1.2.3-r0 | MIT |
| `libxcvt` | 0.1.3-r0 | custom |
| `libxdamage` | 1.1.7-r0 | MIT |
| `libxdmcp` | 1.1.5-r1 | MIT |
| `libxext` | 1.3.7-r0 | MIT |
| `libxfixes` | 6.0.2-r0 | MIT |
| `libxfont2` | 2.0.10-r0 | MIT |
| `libxft` | 2.3.9-r0 | MIT |
| `libxi` | 1.8.4-r0 | MIT AND X11 |
| `libxinerama` | 1.1.6-r0 | MIT |
| `libxkbcommon` | 1.13.2-r0 | MIT AND MIT-open-group AND HPND AND HPND-sell-variant AND LicenseRef-digital-equipment-corporation |
| `libxkbfile` | 1.2.0-r0 | MIT |
| `libxml2` | 2.13.9-r5 | MIT |
| `libxmu` | 1.3.1-r0 | MIT |
| `libxrandr` | 1.5.5-r0 | MIT |
| `libxrender` | 0.9.13-r0 | MIT |
| `libxshmfence` | 1.3.3-r0 | MIT |
| `libxt` | 1.3.1-r0 | MIT |
| `libxtst` | 1.2.6-r0 | MIT |
| `libxxf86vm` | 1.1.7-r0 | MIT |
| `llvm23-libs` | 23.1.6-r0 | Apache-2.0 |
| `lxterminal` | 0.4.0-r2 | GPL-2.0-or-later |
| `lz4-libs` | 1.10.0-r1 | BSD-2-Clause AND GPL-2.0-or-later |
| `mcookie` | 2.42.4-r3 | Public-Domain |
| `mdev-conf` | 4.11.2-r0 | MIT |
| `menu-cache` | 1.1.0-r1 | GPL-2.0+ |
| `mesa` | 26.3.2-r0 | MIT AND SGI-B-2.0 AND BSL-1.0 |
| `mesa-egl` | 26.3.2-r0 | MIT AND SGI-B-2.0 AND BSL-1.0 |
| `mesa-gbm` | 26.3.2-r0 | MIT AND SGI-B-2.0 AND BSL-1.0 |
| `mesa-gl` | 26.3.2-r0 | MIT AND SGI-B-2.0 AND BSL-1.0 |
| `mesa-gles` | 26.3.2-r0 | MIT AND SGI-B-2.0 AND BSL-1.0 |
| `mkfontscale` | 1.2.4-r0 | MIT |
| `mpdecimal` | 4.0.1-r0 | BSD-2-Clause |
| `mtdev` | 1.1.7-r0 | MIT |
| `musl` | 1.2.6-r7 | MIT |
| `musl-utils` | 1.2.6-r7 | MIT AND BSD-2-Clause AND GPL-2.0-or-later |
| `nano` | 9.4-r0 | GPL-3.0-or-later |
| `ncurses` | 6.6_p20261114-r0 | X11 |
| `ncurses-terminfo-base` | 6.6_p20261114-r0 | X11 |
| `netsurf` | 3.11-r1 | GPL-2.0-or-later |
| `nettle` | 3.10.2-r0 | GPL-2.0-or-later OR LGPL-3.0-or-later |
| `nghttp2-libs` | 1.71.0-r0 | MIT |
| `onboard` | 1.4.4.5-r0 | GPL-3.0-only |
| `onboard-pyc` | 1.4.4.5-r0 | GPL-3.0-only |
| `openbox` | 3.6.1-r8 | GPL-2.0-or-later |
| `openbox-libs` | 3.6.1-r8 | GPL-2.0-or-later |
| `openrc` | 0.64.3-r1 | BSD-2-Clause |
| `openrc-user` | 0.64.3-r1 | BSD-2-Clause |
| `p11-kit` | 0.26.2-r1 | BSD-3-Clause |
| `pango` | 1.58.2-r0 | LGPL-2.1-or-later |
| `pcmanfm` | 1.4.0-r0 | GPL-2.0-or-later |
| `pcre2` | 10.49-r0 | BSD-3-Clause |
| `pixman` | 0.46.4-r0 | MIT |
| `pkgconf` | 3.0.11-r0 | ISC |
| `py3-cairo` | 1.28.0-r1 | LGPL-2.0-or-later |
| `py3-cairo-pyc` | 1.28.0-r1 | LGPL-2.0-or-later |
| `py3-dbus` | 1.4.0-r1 | MIT |
| `py3-dbus-pyc` | 1.4.0-r1 | MIT |
| `py3-gobject3` | 3.58.1-r0 | LGPL-2.1-or-later |
| `py3-gobject3-atspi` | 2.62.2-r0 | LGPL-2.1-or-later |
| `py3-gobject3-atspi-pyc` | 2.62.2-r0 | LGPL-2.1-or-later |
| `py3-gobject3-pyc` | 3.58.1-r0 | LGPL-2.1-or-later |
| `pyc` | 3.14.11-r0 | PSF-2.0 |
| `python3` | 3.14.11-r0 | PSF-2.0 |
| `python3-pyc` | 3.14.11-r0 | PSF-2.0 |
| `python3-pycache-pyc0` | 3.14.11-r0 | PSF-2.0 |
| `readline` | 8.3.3-r1 | GPL-3.0-or-later |
| `scanelf` | 1.3.11-r0 | GPL-2.0-only |
| `shared-mime-info` | 2.4-r7 | GPL-2.0-or-later |
| `simdutf` | 9.4.0-r0 | Apache-2.0 OR MIT |
| `sound-theme-freedesktop` | 0.8-r2 | CC-BY-SA-3.0 AND GPL-2.0-or-later AND GPL-2.0-only AND CC-BY-3.0 |
| `spirv-tools` | 1.4.357.0-r0 | Apache-2.0 |
| `sqlite-libs` | 3.54.1-r1 | blessing |
| `ssl_client` | 1.38.0-r13 | GPL-2.0-only |
| `startup-notification` | 0.12-r8 | LGPL-2.0-or-later |
| `sudo` | 1.9.17_p2-r4 | custom ISC |
| `tiff` | 4.7.2-r0 | libtiff |
| `tint2` | 17.1.3-r1 | GPL-2.0-only |
| `udev-init-scripts` | 35-r1 | GPL-2.0-only |
| `udev-init-scripts-openrc` | 35-r1 | GPL-2.0-only |
| `util-macros` | 1.20.2-r0 | MIT |
| `vte3` | 0.85.0-r1 | LGPL-2.0-or-later |
| `vte3-profile` | 0.85.0-r1 | LGPL-2.0-or-later |
| `wayland-libs-client` | 1.26.0-r0 | MIT |
| `wayland-libs-cursor` | 1.26.0-r0 | MIT |
| `wayland-libs-egl` | 1.26.0-r0 | MIT |
| `xauth` | 1.1.5-r0 | custom |
| `xcb-util` | 0.4.1-r3 | MIT |
| `xdotool` | 4.20260303.1-r0 | BSD-3-Clause |
| `xf86-input-evdev` | 2.11.0-r0 | MIT |
| `xf86-video-fbdev` | 0.5.0-r6 | MIT |
| `xinit` | 1.4.4-r0 | MIT |
| `xinput` | 1.6.4-r2 | MIT |
| `xkbcomp` | 1.5.0-r0 | MIT |
| `xkeyboard-config` | 2.49-r0 | MIT |
| `xmodmap` | 1.0.11-r1 | MIT |
| `xorg-server` | 21.1.26-r0 | MIT |
| `xorg-server-common` | 21.1.26-r0 | MIT |
| `xprop` | 1.2.8-r0 | MIT |
| `xrandr` | 1.5.4-r0 | MIT |
| `xrdb` | 1.2.2-r0 | MIT |
| `xwininfo` | 1.1.6-r0 | MIT |
| `xz-libs` | 5.8.5-r0 | GPL-2.0-or-later AND 0BSD AND Public-Domain AND LGPL-2.1-or-later |
| `zlib` | 1.4-r0 | Zlib |
| `zstd-libs` | 1.6.0-r1 | BSD-3-Clause OR GPL-2.0-or-later |

</details>

### Project-authored material

| Material | License / status | Notes |
|---|---|---|
| `btn-work/gpio-s5l8930.c` | `GPL-2.0-only` | Kernel GPIO/GPIOIC driver based on S5L8930 register maps from OpeniBoot; not derived from Asahi Linux code. Also included in `kernel/linux-6.17-ipad1g.patch`. |
| `kernel/linux-6.17-ipad1g.patch`, `kernel/config-6.17-ipad1g`, `kernel/initramfs-init` | `GPL-2.0-only` (kernel patch/config; init script project-authored MIT) | Full non-touch kernel patch against the upstream base commit, release configuration, and embedded initramfs `/init` script. |
| `kernel/pmu_i2c_probe/` | `GPL-2.0` (`GPL-2.0-only` in SPDX terms) | S5L8930 I2C0 D1815 PMU probe / `VLDO_6` power-enable module embedded in the release `zImage` initramfs, with its external-module `Makefile`. |
| `kernel/README.md` | Project documentation | Build instructions and notes on the unused experimental touch sources retained in the full build-tree corresponding-source tarball. |
| `desktop-work/libpixbufloader-png.c`, `desktop-work/build_png_loader.sh` | `MIT` | Project-authored minimal in-process PNG `GdkPixbufModule` using gdk-pixbuf and libpng public APIs (not copied from gdk-pixbuf implementation; gdk-pixbuf 2.42.12 source is already in `rootfs-corresponding-sources.tar.gz`) and its build script. |
| `desktop-work/ipad1-buttond.c`, `desktop-work/ipad1-desktopd.c` | `MIT` | Physical-button daemon and wallpaper/metrics daemon. |
| `desktop-work/` configs, startup scripts, wallpaper | `MIT` | Openbox, tint2, PCManFM/LibFM, desktop entries and wallpaper. |
| `handoff_617_run.py` | `MIT` | Linux-native handoff automation: runs `loadibec`/`oibc` locally over USB and a PTY; no SSH or embedded credentials. |
| `docs/`, `scripts/build-rootfs.sh`, `payload_jump.bin`, `SHA256SUMS.txt` | Project-authored | Boot/DFU documentation, QEMU desktop screenshots, reproducible rootfs builder, 48-byte OpeniBoot handoff trampoline and checksum manifest; no third-party code except the referenced/credited components above. |

### Source availability and license texts

All GPL/LGPL corresponding sources are hosted next to the release binaries
in the release assets (and mirrored under `release/` in the local workspace),
not merely linked to third-party sites.

**License texts:** the copyright notice `Copyright (c) 2026 JohnMama12`
applies to project-authored code and documentation only. The license texts
themselves and all upstream/third-party components retain their original
authorship and copyright notices.

- [`LICENSE.GPL-2.0.txt`](LICENSE.GPL-2.0.txt) - GNU GPL v2.0 (Linux kernel,
  lead modules and GPL-2.0 Alpine packages).
- [`LICENSE.GPL-3.0.txt`](LICENSE.GPL-3.0.txt) - GNU GPL v3.0 (OpeniBoot and
  GPL-3.0 packages/tools).
- [`LICENSE.LGPL-2.1.txt`](LICENSE.LGPL-2.1.txt) -
  [`LICENSE.LGPL-3.0.txt`](LICENSE.LGPL-3.0.txt) - GNU LGPL texts for LGPL
  components in the Alpine rootfs.
- [`LICENSE.MIT.txt`](LICENSE.MIT.txt) - MIT license for project-authored
  code and MIT-licensed components, with the project copyright notice
  (`Copyright (c) 2026 JohnMama12`).

These texts are shipped in the repository, next to the release binaries, and
inside `ipad1-rootfs-alpine325.tar.gz` under
`/usr/share/licenses/ipad1/`. `scripts/build-rootfs.sh` installs them.

**OpeniBoot (GPL-3.0, modified):**

- Upstream: [`iDroid-Project/openiBoot`](https://github.com/iDroid-Project/openiBoot)
  at base commit `866562fdb1cfd019bcd77885c80fbf0af65d5c15`.
- Full authoritative diff against that commit:
  [`sources/openiboot-ipad1.patch`](sources/openiboot-ipad1.patch) - includes
  the 23 modified tracked files, new `plat-a4/diagtext.c`,
  `plat-a4/touchprobe.c`, `mk8900image/XPWN-BUILDING.txt`,
  `mk8900image/build_xpwn_libs.sh`, and the dated `MODIFICATION-NOTICE.txt`
  (with the corrected `https://github.com/JohnMama12/ipad-1-linux` URL).
- Complete patched source tree (including all top-level build/helper `*.py`
  scripts, `LICENSE.txt`, `MODIFICATION-NOTICE.txt`, and the bundled xpwn
  source snapshot under `mk8900image/xpwn-source/`):
  [`sources/openiboot-ipad1-patched-tree.tar.gz`](sources/openiboot-ipad1-patched-tree.tar.gz).
  The six upstream prebuilt `mk8900image/{x86,x86_64,mac-x86}/lib{common,xpwn}.a`
  archives are omitted; rebuild `libcommon.a` and `libxpwn.a` from the bundled
  xpwn source with `sh mk8900image/build_xpwn_libs.sh` (details in
  `mk8900image/XPWN-BUILDING.txt`).
- Dated modification notice: modifications by JohnMama12 dated
  2026-11-10 through 2026-12-24 (last source change 2026-12-24; release
  `ipad_1g_openiboot.bin` built 2026-12-24). Build on the build box with
  `arm-none-eabi-gcc 14.2.1`, `scons 4.8.1`:
  `CROSS=arm-none-eabi- scons iPad1G` (the patched tree contains the exact
  build helper scripts). The binary reports
  `openiboot 0.3 commit 866562f for iPad 1G`. The source and binary include
  the compiled-in `plat-a4/touchprobe.c` diagnostic command.
- Release copies: `openiboot-ipad1.patch` and
  `openiboot-ipad1-patched-tree.tar.gz` next to the binaries.

**Linux kernel and initramfs (GPL-2.0 / MIT):**

- Hosted next to the release binary as
  `kernel-6.17-ipad1g-full-tree.tar.gz` (SHA-256
  `6d71e5c57fb5bd5efb71d9ac6b0d1c0c7c686d8821fbadff2ce614dc15c9f52a`):
  the complete patched Linux 6.17 kernel source tree actually used to build
  `zImage-k48-6.17`, with the exact build `.config` (build-host
  `CONFIG_INITRAMFS_SOURCE` path), all modified/untracked driver and firmware
  source files, and `IPAD1G-BUILD-NOTES.txt` documenting base/build commits,
  toolchain, commands and artifact hashes. It necessarily retains the unused
  experimental touch sources/config options that were not linked into the
  shipped kernel.
- [`kernel/linux-6.17-ipad1g.patch`](kernel/linux-6.17-ipad1g.patch) -
  complete non-touch kernel patch against `archeYR/linux` commit
  `8e79d535d2068ae9b9475d2e6850a6edd67fad5b`.
- [`kernel/config-6.17-ipad1g`](kernel/config-6.17-ipad1g) - release config.
- [`kernel/initramfs-init`](kernel/initramfs-init) - embedded `/init` script.
- [`kernel/pmu_i2c_probe/`](kernel/pmu_i2c_probe/) - PMU probe module source
  and `Makefile`; GPIO module source is
  [`btn-work/gpio-s5l8930.c`](btn-work/gpio-s5l8930.c) (also in the kernel
  patch).
- [`kernel/README.md`](kernel/README.md) - kernel/initramfs build notes.
- [`build-tiny-initramfs.sh`](build-tiny-initramfs.sh) - exact initramfs
  assembly script used for the release (BusyBox 1.38.0-r13 + musl 1.2.6-r7 +
  `gpio-s5l8930.ko` + `pmu_i2c_probe.ko` + `/init`).
- Initramfs corresponding-source bundle hosted next to the release binaries as
  `initramfs-corresponding-sources.tar.gz` (also
  [`sources/initramfs-corresponding-sources.tar.gz`](sources/initramfs-corresponding-sources.tar.gz)):
  exact Alpine 3.25.1 `main/busybox` APKBUILD/patches/`busyboxconfig` and
  upstream `busybox-1.38.0.tar.bz2`; exact `main/musl` APKBUILD/patches and
  `musl-1.2.6.tar.gz`; module sources; `initramfs-init`; assembly script;
  licenses; and the exact `initramfs-tiny.cpio.gz` checksum/file list
  (1,099,860 bytes, SHA-256
  `75bec82b92f6559eb264ef828011d795c3989d85c9a9cc153edd532458635313`).

**Alpine Linux rootfs (232 packages, 105 GPL/LGPL package entries from 71 origins):**

- Hosted next to `ipad1-rootfs-alpine325.tar.gz` as
  `rootfs-corresponding-sources.tar.gz` (also mirrored in local `release/`).
- Contains the exact Alpine aports APKBUILD, patches and auxiliary files for
  all 71 GPL/LGPL package origins from Alpine aports commit
  `62d3348bd861a4c1b712799a830d485b33657803` (`aports-3.25.1/{main,community}`),
  plus the full aports snapshot tarballs for provenance.
- Includes the older pinned `gdk-pixbuf 2.42.12-r1` (`main/gdk-pixbuf` from
  Alpine aports 3.22-stable commit
  `d77ed6bacf6fda6eba739ba0b578b5a769c6b385`) APKBUILD/patches and upstream
  `gdk-pixbuf-2.42.12.tar.xz`; the runtime gdk-pixbuf library/loaders in the
  rootfs are overridden with 2.42.12 from Alpine 3.22 to avoid the `glycin`
  loader on low-RAM hardware (license remains `LGPL-2.1-or-later`).
- Contains all 78 upstream source archives referenced by those APKBUILDs;
  all 310 `sha512sums` entries in the included APKBUILDs were verified
  against the bundled files.
- Also includes `rootfs-installed.txt` (exact installed APK database with
  versions/licenses), `MANIFEST.tsv`, project-authored rootfs sources under
  `project/desktop-work/` (including the custom PNG loader), license texts,
  and `SHA256SUMS`. The rootfs tarball itself ships the project-level license
  texts under `/usr/share/licenses/ipad1/`, but not per-package license files
  because Alpine APK packages omit them; package license metadata is in
  `rootfs-installed.txt`.
- `scripts/build-rootfs.sh` documents and automates the rootfs assembly,
  including gdk-pixbuf 2.42.12 override, custom PNG loader build/install,
  license installation, and tarball packaging.

If you redistribute these binaries, keep the corresponding source bundles,
license texts, and dated modification notices available together with the
binaries as required by `GPL-2.0-only`, `GPL-3.0`, `LGPL-2.1`, `LGPL-3.0`,
`MIT` and the other upstream licenses. Experimental
Zephyr-2/BCM5974/Cascadia touch code is excluded from the repository's
non-touch kernel patch and from the shipped kernel image/rootfs, but is
retained as unused source in the full kernel build-tree corresponding-source
tarball; OpeniBoot's compiled-in `touchprobe` diagnostic is included in the
OpeniBoot corresponding source and release binary.
