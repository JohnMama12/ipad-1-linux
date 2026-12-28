# iPad 1 (k48 / S5L8930) Linux 6.17 kernel source

This directory contains the non-touch source changes used to produce the
released `zImage-k48-6.17`, together with the GPL-licensed module source
embedded in its initramfs. The full patched kernel build tree actually used
for the build is hosted next to the release binary as
`kernel-6.17-ipad1g-full-tree.tar.gz` (see below).

## Files

- `linux-6.17-ipad1g.patch` — full patch against upstream commit
  `8e79d535d2068ae9b9475d2e6850a6edd67fad5b` in
  [`archeYR/linux`](https://github.com/archeYR/linux) (branch `apple-n90`).
  The patch includes the `k48` device tree, S5L8930 platform/USB/PHY changes,
  and the `gpio-s5l8930` GPIO/GPIOIC driver. All kernel code is
  `GPL-2.0-only` unless a file says otherwise.
- `config-6.17-ipad1g` — kernel configuration used for the release build,
  with the build-host initramfs path cleared. Set `CONFIG_INITRAMFS_SOURCE`
  to the generated initramfs `cpio.gz` before building.
- `initramfs-init` — `/init` script from the embedded initramfs.
- `pmu_i2c_probe/` — GPL-2.0 source and external-module `Makefile` for the
  `pmu_i2c_probe.ko` module embedded in the initramfs (enables PMU `VLDO_6`
  accessory-port power and probes the D1815 PMU).

## Full patched kernel build tree (hosted with the release)

`kernel-6.17-ipad1g-full-tree.tar.gz` next to the release binary is the
complete patched Linux 6.17 source tree actually used to build the release
`arch/arm/boot/zImage` (and the appended `s5l8930-apple-k48.dtb`). It is the
exact build-host working tree:

- upstream base commit `8e79d535d2068ae9b9475d2e6850a6edd67fad5b`
  ("Add kernel config for S5L8930") from `archeYR/linux` branch `apple-n90`;
- build-tree HEAD commit `d17ac6194` ("ipad1 (k48/S5L8930): add
  Zephyr2/BCM5974 SPI touchscreen driver");
- all 16 uncommitted modified tracked files from the build host, including
  `arch/arm/boot/dts/samsung/s5l8930-apple-k48.dts`,
  `drivers/gpio/{Kconfig,Makefile}`, `drivers/input/touchscreen/bcm5974-spi.c`,
  `drivers/input/touchscreen/{Kconfig,Makefile}`, `drivers/spi/spi-s5l8930.c`,
  `drivers/phy/samsung/phy-s5l8702-usb2.c`, and the DWC2 USB files;
- untracked build-tree sources `drivers/gpio/gpio-s5l8930.c`,
  `drivers/input/touchscreen/apple-z2.c`, `firmware/mtcal.bin`, and
  `firmware/multitouch/K48.mtprops`;
- the exact build `.config` and `IPAD1G-BUILD-NOTES.txt` (base and HEAD
  commits, toolchain, build commands, and `zImage`/DTB hashes).

Backup files (`*.bak*`, `*.orig`) and build outputs (`*.o`, `*.ko`, `vmlinux`,
`System.map`, generated DTBs, etc.) are excluded from the tarball. The exact
build `.config` contains `CONFIG_INITRAMFS_SOURCE="/home/user/ipad1-build-initramfs/initramfs-tiny.cpio.gz"`
from the build host; adjust that path or use the sanitized
`config-6.17-ipad1g` in this directory together with the extracted initramfs
from `initramfs-corresponding-sources.tar.gz`.

## Experimental touch code

The experimental Zephyr-2 / BCM5974 / GRAPE touch stack is **not** part of
the non-touch patch in this directory (`linux-6.17-ipad1g.patch`) and was not
linked into `zImage-k48-6.17` or distributed in the release rootfs/initramfs.
The patch therefore does not modify or add:

- `drivers/input/touchscreen/bcm5974-spi.c` (includes a device-specific
  calibration blob)
- `drivers/input/touchscreen/apple-z2.c` and the touch-only modifications to
  `apple_z2.c`, `Kconfig`, and `Makefile`
- `drivers/spi/spi-s5l8930.c` and the SPI Kconfig/Makefile additions
- `drivers/pinctrl/pinctrl-apple-gpio.c` and the pinctrl Kconfig change
- Project-Cascadia-derived files and Zephyr-2 touch protocol material

However, the full build-tree corresponding-source tarball is the exact tree
used to produce the release `zImage`, so it retains those unused touch/SPI
sources, the `firmware/mtcal.bin` and `firmware/multitouch/K48.mtprops` files,
and the inherited build config options `CONFIG_TOUCHSCREEN_APPLE_Z2=m` and
`CONFIG_SPI_S5L8930=m` (`CONFIG_TOUCHSCREEN_BCM5974_SPI` is not set). Those
modules were not linked into `vmlinux`/`zImage` and are not present in the
release rootfs or embedded initramfs. The released kernel image contains only
the non-touch built-in changes above, the compiled `k48` DTB, and the initramfs
modules `gpio-s5l8930.ko` and `pmu_i2c_probe.ko`; their source is in this
directory and `btn-work/gpio-s5l8930.c`. The DTB retains the hardware nodes
present in the release DTB.

## Building

For the exact release corresponding source, extract
`kernel-6.17-ipad1g-full-tree.tar.gz` and build inside
`linux-6.17-ipad1g/` using its `.config` (and see
`IPAD1G-BUILD-NOTES.txt`). To build from the sanitized non-touch patch in this
repository instead:

```sh
git clone https://github.com/archeYR/linux.git
cd linux
git checkout 8e79d535d2068ae9b9475d2e6850a6edd67fad5b
git apply /path/to/ipad-1-linux/kernel/linux-6.17-ipad1g.patch
cp /path/to/ipad-1-linux/kernel/config-6.17-ipad1g .config

# Build the kernel, modules, and k48 DTB:
make ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- olddefconfig
make ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- -j$(nproc) zImage modules dtbs

# Build the out-of-tree PMU module against this tree:
make -C /path/to/ipad-1-linux/kernel/pmu_i2c_probe \
     ARCH=arm CROSS_COMPILE=arm-linux-gnueabihf- \
     KDIR=$PWD modules

# Assemble the image with the appended k48 DTB:
cat arch/arm/boot/zImage \
    arch/arm/boot/dts/samsung/s5l8930-apple-k48.dtb \
    > zImage-k48-6.17
```

The initramfs used by the release contains BusyBox 1.38.0-r13 and musl
1.2.6-r7 from the Alpine 3.25.1 packages listed in the main README,
`lib/modules/6.17.0-rc1+/pmu_i2c_probe.ko`,
`lib/modules/6.17.0-rc1+/gpio-s5l8930.ko`, and the `initramfs-init` script.
The exact assembly script is [`../build-tiny-initramfs.sh`](../build-tiny-initramfs.sh)
(run on the build host after building the kernel/modules and placing the
Alpine `busybox-1.38.0-r13.*.apk` and `musl-1.2.6-r7.*.apk` packages in
`/home/user/ipad1-packages`). The initramfs corresponding-source bundle
(`initramfs-corresponding-sources.tar.gz`, hosted next to the release
binaries) contains the exact BusyBox APKBUILD/patches/`busyboxconfig`,
upstream `busybox-1.38.0.tar.bz2`, musl APKBUILD/patches and
`musl-1.2.6.tar.gz`, the module sources, `initramfs-init`, the assembly
script, and the exact `initramfs-tiny.cpio.gz` listing/checksum. The
released archive is 1,099,860 bytes, SHA-256
`75bec82b92f6559eb264ef828011d795c3989d85c9a9cc153edd532458635313`.

## License

The Linux kernel and these modifications are distributed under
`GPL-2.0-only`. The PMU probe module is `GPL-2.0` (`GPL-2.0-only` in SPDX
terms). The upstream copyright notices and SPDX headers are preserved in the
patch and source files.
