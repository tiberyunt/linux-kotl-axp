# Kotl Linux

Linux 7.3.6 for the Kotl EV9 Alpha platform. UEFI supplies a versioned memory
map and device tree; the resident UNIX PAL personality supplies the OSF CPU
interface. No firmware HWRPB or SRM callbacks are required. Existing Alpha CPU
bookkeeping stays inside the kernel.

The port boots the supplied Gentoo Alpha ISO's real SquashFS userland into
Bash, with glibc 2.42. The boot chain is EDK II → GRUB → LINUX.EFI → UNIX PAL →
Linux → Gentoo. Kernel messages appear on serial and the GOP framebuffer.
The interactive shell uses the serial terminal.

## Build and run

Place this checkout beside `kotl-qemu`, `kotl-firmware`, `kotl-edk2` and
`kotl-grub`. The current build scripts target Apple Silicon macOS with Xcode
command-line tools, Python 3.11+, GNU make, flex/bison and xorriso. Provide the
Alpha cross-toolchain as `toolchain/` (a symlink to the toolchain used by
`kotl-qemu` works). Archives are verified against pinned checksums; expanded
sources and build products live in ignored caches.

From the parent workspace:

```sh
make -C repos/kotl-qemu qemu-kotl
make -C repos/kotl-edk2 edk2-firmware
make -C repos/kotl-linux gentoo GENTOO_ISO=/absolute/path/to/install-alpha-minimal-20260426T153103Z.iso
make -C repos/kotl-linux run-gentoo
```

In this workspace, `make -C repos/kotl-linux gentoo` finds the supplied ISO at
its default location. It writes `build/gentoo-uefi/gentoo-kotl-uefi.iso` without
altering the input ISO. The runner attaches it as an NVMe block device so the
firmware discovers the appended GPT EFI System Partition. It selects part
21564, 2 GiB RAM and a 1080p Bochs display. The EDID refresh rate is
50 Hz so QEMU can encode a 4K preferred timing within its base EDID block. Type shell commands in the terminal
where QEMU was launched; close the display window to exit QEMU.

`run-gentoo` uses prepared artifacts and never invokes a compiler. Rerun
`gentoo` after changing sources; kernel builds are incremental and image
packaging skips unchanged inputs. Select another display size with:

```sh
make -C repos/kotl-linux run-gentoo RESOLUTION=2560x1440
# Also accepted: 1024x768, 1920x1080, 3840x2160.
```

For a serial-only host session (the virtual framebuffer remains enabled):

```sh
python3 repos/kotl-linux/scripts/run-linux.py --gentoo --headless
```

## Verification

The Gentoo Bash/glibc test and screenshot dimensions passed at 1920×1080,
2560×1440 and 3840×2160. The retained-arena regression also passed.

```sh
make -C repos/kotl-linux test-gentoo
python3 repos/kotl-linux/scripts/run-linux.py --gentoo --test --screenshot /tmp/gentoo.png
python3 repos/kotl-edk2/tests/runtime_map.py
```

The Gentoo test waits for the real root, executes Bash commands, checks Linux
7.3.6, queries glibc with `getconf`, and checks the framebuffer's sysfs device.
Split output markers prevent terminal input echo from passing the test. Logs
are saved as `build/gentoo-uefi/gentoo-test.log`; the screenshot option also
checks the rendered display dimensions. The EDK II regression exercises the
actual memory-map wrapper with descriptors crossing the retained runtime
arena, including capacity retries and extended descriptors.

## Source layout and handoff

Maintained kernel changes are `linux73/uefi/linux.patch` and
`linux73/uefi/kernel/`. They retain upstream Alpha exception entry, context
switches and legacy 8 KiB pages. The earlier hardware-only native-entry port
is outside this repository.

`make kernel loader disk` builds a direct-loader ESP. To build a GRUB disk
with a custom initramfs, first build GRUB and then run:

```sh
python3 scripts/make-linux73-uefi-disk.py --grub --initrd /path/to/initrd.cpio.gz
```

These commands run inside this checkout. `make run` boots that prepared disk.
The direct loader reads `EFI/BOOT/VMLINUX.ELF` and optional `INITRD.IMG`. GRUB
instead stages arbitrary paths and passes the shared versioned load-options
packet to `EFI/BOOT/LINUX.EFI`. Both paths use the same final memory map, PAL
selection and ExitBootServices sequence. The GRUB initrd allocation is passed
without another large copy; Linux reserves it before reclaiming loader pages.

## Current limits

This is a single-CPU development port using the full UNIX PAL model. The
Gentoo test starts Bash as PID 1; it does not validate a full OpenRC service
boot. The original SquashFS is mounted from an initramfs with a writable RAM
overlay, requiring 2 GiB RAM and EDK II. The standalone firmware allocator's
current 1 GiB limit is insufficient for this live image.

Linux's Kotl IOMMU/DMA driver and persistent NVMe root support remain pending;
PCI DMA is deliberately denied until mappings are implemented. There is no
network device in the supplied runner. GOP supplies kernel text output;
graphical keyboard input, a desktop and a display login are not implemented.
The early platform bridges for KTIMER and KAIA currently use PAL CSERVE
extensions, documented with the companion firmware port.

Kernel-derived files are GPL-2.0-only; the loader and boot ABI are MIT-licensed.
OpenAI Codex assisted implementation, debugging, tests and documentation.
