# Triton kernel for the OnePlus 7, on Infinity-X

A fork of [Triton](https://github.com/QuinceROMs/Triton_kernel_sm8150_oneplus) by Quince, the new name of the QuinceROMs branch, which is based on [Neptune](https://github.com/0wnerDied/Neptune_kernel_sm8150_oneplus) by 0wnerDied. Nearly all the work here is theirs. This branch keeps their tree, name and history, and adds the fixes needed to run it on the **OnePlus 7 (`guacamoleb`)** with **Infinity-X 4.3** (Android 17).

> [!WARNING]
> Experimental, and tested on one phone, a GM1901. A custom kernel can leave a phone unable to boot, and you flash it at your own risk. Keep the stock `boot.img` and `dtbo.img` of your ROM on a computer. There are no downloads here, only source code.

> [!NOTE]
> This branch reverts [`f6ae7b51c`](https://github.com/QuinceROMs/Triton_kernel_sm8150_oneplus/commit/f6ae7b51c) from Triton, which suspends the USB controller without a cable. I suspect that it can damage files in `/data`: it happened on my OnePlus 7 with that commit, and there has been no new damage since the revert. It is one phone and the cause is not proven. The details are in the message of the revert.

This project is not affiliated with OnePlus, Neptune, Triton, QuinceROMs, KernelSU Next or Infinity-X. Please do not report its bugs to them.

## What this branch adds

The commits on top of `f7596f705` in `7.3.x-A17` of Triton:

| Area | Change |
| --- | --- |
| Calls | The earpiece works on Infinity-X 4.3. A repeated volume step no longer silences the call |
| Charging | Plugging in a phone that is off shows the charging screen. A PC port is never asked for more current than it can supply, which could drop the USB connection |
| Vibration | Effects tuned against the stock kernel |
| Touch | Firmware is only replaced if it is broken. The fingerprint position is right with the screen off |
| Camera | The phone no longer goes to sleep while the camera is powered. That hung it and left the phone without its front camera until a reboot |
| Video | The rotator has a fixed device number |
| KernelSU Next | The normal branch of KernelSU Next 3.5.0, in place of the legacy one that Triton carries, with susfs 2.4.0 built in. See [KernelSU Next](#kernelsu-next) |
| Sensors, power | The nodes and values that the Infinity-X services expect. GPU battery limits that follow the overclock |
| Neptune | 29 commits by 0wnerDied that the original branch does not have, mostly for sleep, Wi-Fi, binder and power |
| QuinceROMs | Two fixes by Quince that are no longer in their branch |

Triton has taken in other fixes that started here, some of them improved by Quince, so they are no longer separate commits: the netlink rules for mobile data, the color profiles of the OnePlus 7 panel (which [OnePlus 7 Wide AMOLED Gamut](https://github.com/juanmacasado/oneplus-7-wide-amoled-gamut) uses), the fingerprint highlight requested with the screen off, the current limit of USB-A cables, the detection of floating chargers and the clean stop of the video encoder. Triton also has its own fixes for a camera that fails to start and for the restart to fastboot with the alert slider.

Three commits of the original branch are reverted: the USB change in the note above, the one that leaves KernelSU Next out of the build, and the one that forces a 6 GB zram. The GPU overclock to 757 MHz comes from the original branch and is kept.

## State

- The previous version of this branch, on `3a3b6e536`, is in daily use since 29 December 2026. Calls, mobile data, Wi-Fi, fingerprint, camera, video, vibration, charging and sleep have been checked on the phone with it or with the builds before it.
- On top of Triton, with the revert, it has been in use since 31 December 2026. There have been no file system errors since then, and sleep without a cable is good.
- The normal branch of KernelSU Next has been on the phone since 1 January 2027. Root, modules, susfs, Zygisk, SELinux hiding and mobile data work. In the first 19 hours there were no reboots, kernel warnings, file system errors or modem crashes, and a scan of the whole data partition found no new damage. Idle battery use is the same as before the change. The same code also passed its tests in a virtual machine with the memory and lock checkers of the kernel.
- Bluetooth audio works, tried on 1 January 2027. The OnePlus fast charger is not tested. Neither are other models than the GM1901.

## Building

You need Linux, Python 3, LLVM with Clang and LLD, and the usual kernel build tools. The path of the tree must not contain spaces.

```bash
TARGET=guacamoleb ./build.sh
```

The output is in `out/arch/arm64/boot`.

## Boot images

`pack.sh`, from the original project, does not accept the ramdisk of Infinity-X. Use `scripts/make_infinityx_boot_pair.py` instead. It puts the kernel into the `boot.img` and `dtbo.img` of your own ROM, and needs `fdtput` and `fdtoverlay` (package `dtc` or `device-tree-compiler`) and `avbtool` from AOSP.

Take both files from the OTA package of the **exact build that is on the phone**, or from a backup of the stock partitions:

```bash
scripts/make_infinityx_boot_pair.py --stock-boot path/to/boot.img --stock-dtbo path/to/dtbo.img --out images
```

The script never talks to a phone. It keeps the ramdisk and the entries of other boards, checks the result, and stops if the ROM or the board is not the known one. Do not share the images: they contain files of your ROM.

`boot` and `dtbo` only work as a pair. With an unlocked bootloader, flash both to the slot that the ROM uses, without rebooting in between. For slot `b`:

```bash
fastboot flash boot_b images/boot.img
fastboot flash dtbo_b images/dtbo.img
fastboot reboot
```

To go back, flash the stock pair the same way. A ROM update replaces both, so make them again from the new build.

## KernelSU Next

This kernel has the normal branch of KernelSU Next 3.5.0. Triton has the legacy one, which is meant for older kernels. The driver comes from [pershoot's `dev-susfs` branch](https://github.com/pershoot/KernelSU-Next/tree/dev-susfs), and its hooks are adapted here to Linux 7.3 and to the built-in susfs.

Use the 3.5.0 app, which shows the driver as v3.5.0 (33808). The app and the kernel must have the same interface version, 7 here. If they do not match, the modules are not loaded at boot. Flash the kernel, install the app and open it once, which installs its `ksud`, and only then reboot. To go back to an older kernel, go back to its app the same way.

What is different from the legacy branch:

- **SELinux hiding is off by default.** The legacy driver had it on. To turn it on and keep it, run this as root and reboot. The first command may answer "Try again", because the change only works from the next boot on:

  ```bash
  ksud feature set selinux_hide 1
  ksud feature save
  ```

- An app that gets root while it is open must be closed and opened again.
- The `TRY_UMOUNT` option of susfs is not available.

## Mobile data on Infinity-X

The policy of the ROM limits the netlink messages that `netmgrd` may send, and Linux 7.3 enforces it. Without extra rules there is no mobile data. `scripts/infinityx-mobile-data` is a small KernelSU module that adds them:

```bash
cd scripts/infinityx-mobile-data && zip ../../infinityx-mobile-data.zip module.prop sepolicy.rule
```

## Related projects

- [OnePlus 7 Wide AMOLED Gamut](https://github.com/juanmacasado/oneplus-7-wide-amoled-gamut): a KernelSU / Magisk module that adds the native gamut of the panel to the color profiles of the ROM. This kernel has the color matrices it needs, and [its documentation](https://github.com/juanmacasado/oneplus-7-wide-amoled-gamut/blob/main/docs/KERNEL.md) explains how the two fit together. The four original profiles work without the module.

## Credits

- **0wnerDied**: Neptune, the port of these phones to Linux 7.3
- **Quince** and the other authors in this history: Triton
- **KernelSU Next** and **susfs**, by their authors, and **pershoot** for the branch that joins them
- Linux, the Android common kernel, and the GPL sources published by Qualcomm and OnePlus

Commits taken from other branches keep their author, date and message, and name the original commit at the end. If a credit is missing or wrong, please open an issue.

The changes made here were written with the help of an AI assistant, which is credited in each commit.

## License

GPL-2.0-only with the Linux syscall note, like the original project. See [COPYING](../COPYING) and [LICENSES](../LICENSES). Individual files may state another compatible license. The files in `firmware/` are part of the original project and belong to their vendors; this branch does not add or change any.
