# iPad 1 (k48 / S5L8930) Linux 6.17 kernel source

This directory contains the source changes used to produce the released
`zImage-k48-6.17`, together with the GPL-licensed module source embedded in
its initramfs.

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

## Excluded experimental touch code

Per project licensing policy, the experimental Zephyr-2 / BCM5974 / GRAPE
touch stack is **not** part of this repository. The patch therefore does not
modify or add:

- `drivers/input/touchscreen/bcm5974-spi.c` (includes a device-specific
  calibration blob)
- `drivers/input/touchscreen/apple-z2.c` and the touch-only modifications to
  `apple_z2.c`, `Kconfig`, and `Makefile`
- `drivers/spi/spi-s5l8930.c` and the SPI Kconfig/Makefile additions
- `drivers/pinctrl/pinctrl-apple-gpio.c` and the pinctrl Kconfig change
- Project-Cascadia-derived files and Zephyr-2 touch protocol material

Those drivers were built as loadable modules in the development tree but were
not included in `zImage-k48-6.17` or in the release rootfs/initramfs. The
released kernel image contains only the non-touch built-in changes above, the
compiled `k48` DTB, and the initramfs modules `gpio-s5l8930.ko` and
`pmu_i2c_probe.ko`; their source is in this directory and
`btn-work/gpio-s5l8930.c`. The DTB retains the hardware nodes present in the
release DTB, but no touch driver code is included.

## Building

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
