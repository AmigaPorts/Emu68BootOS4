# Emu68BootOS4

An experimental 68k loader for AmigaOS 4 Classic on Emu68. It reads a KickLayout,
relocates the kernel and modules, and can transfer control through `powerpc.library`.

Supply your own OS files. From the root of your AmigaOS 4 volume, run
`Emu68BootOS4 Kickstart/KickLayout-A4000 Default`. An optional final argument
sets the kernel command line. Quote it if it contains spaces. This checks the
layout and returns to the shell.

To boot, enable PPC in Emu68, provide `powerpc.library` V15 or newer and use
`Emu68BootOS4 --boot <KickLayout>` before Workbench. A successful handoff
does not return. Use a layout and drivers appropriate for your hardware.

When a layout includes `devicetree.resource.kmod`, the loader stages
`emu68.dtb` from the running 68k `devicetree.resource`. An explicit
`emu68.dtb` module takes precedence.

## Boot the Classic installation CD

Start AmigaOS 3 with PPC enabled and mount the Final Edition Classic disc
as `CD0:`. In QEMU, attach the ISO as a read-only CD drive. No installed
OS4 disk is required to start the installer.

### PiStorm preflight

Use the layout on the Classic CD that matches your Amiga. The supplied
`examples/KickLayout-CD` is for Q35 PCs. A request for `UT0:` comes from
that example.

If the ISO is mounted as `FCD0:` and `CD0:` is unused, run
`C:Assign CD0: FCD0:` for this check only. Skip the assign if the disc
is already on `CD0:`.

```text
Stack 131072
C:Emu68BootOS4 --cd CD0: Kickstart/KickLayout-A1200 Default
```

For an A4000 use `Kickstart/KickLayout-A4000`. A relative layout path
starts in `CD0:System/`. An explicit path such as `SYS:MyLayout` opens
the file on the running AmigaOS 3 system. Inside the layout, `SYS:` and
`C:` still refer to the CD's System and System/C drawers.

Preflight returns to the shell. OS4 needs its own driver to reopen the
disc after handoff. An AmigaOS 3 assign or ISO mount cannot provide that
access. Both layouts passed preflight in PiStorm16 QEMU. Booting the
installer on PiStorm remains unverified.

### Q35 with VirtIO VGA

The tested setup uses a single 1024×768 VirtIO VGA display, an AHCI boot
disk on unit 0 and the Classic CD on unit 1. It reached the Installation
Utility from the 53.71 disc with kernel 53.70. Both versions of
`sata.device` need ATAPI support.

1. Install the loader as `UT0:C/Emu68BootOS4` on a dedicated AmigaOS 3
   boot partition. Copy [KickLayout-CD](examples/KickLayout-CD) and the
   installer [diskboot.config](examples/q35-cd/diskboot.config) to its root.
   The line `sata.device 2 2` scans units 0 and 1 for optical media.
   Keep any hard disk boot configuration separate.
2. Copy the PPC modules listed with the `UT0:` prefix to that partition.
   The loader archive does not include them. Replace `UT0:` throughout
   the layout and commands if your partition has a different name.
3. If the CD is not mounted yet, copy the AmigaOS 3 CD0 mount file to
   `UT0:CD0`. Set `Device = sata.device`, `Unit = 1` and `SectorSize = 2048`.
   With `L:CDFileSystem` available, run `C:Mount UT0:CD0`.
4. Before Workbench, set the shell stack and run the preflight check.
   If it passes, run the final command to boot the CD.

```text
Stack 131072
UT0:C/Emu68BootOS4 --cd CD0: UT0:KickLayout-CD
UT0:C/Emu68BootOS4 --boot --cd CD0: UT0:KickLayout-CD
```

At CDWelcome choose **Install**, then **Use Defaults** to open the wizard.

`--cd` checks the installer files and supplies the OS4 boot device name.
After handoff, OS4 must be able to reopen the disc through its own driver.
`--iso` can read modules from an image file but cannot mount it for OS4.
For an Amiga with a physical CD drive, use a Classic layout and an OS4
driver for its controller. The Q35 layout is specific to PC hardware.

## Build

First build the entry code in `amigadev/crosstools:ppc-amigaos`.

```sh
cmake -S . -B build-ppc -DPPC_CRT=custom -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE=/opt/ppc-amigaos/lib/ppc-amigaos.cmake
cmake --build build-ppc --target Emu68Handoff_header
```

For the Q35 layouts, also run `cmake --build build-ppc --target PCDisplay.kmod`
and copy `build-ppc/PCDisplay.kmod` to `UT0:`. This optional module filters
the Classic chipset flags reported by `expansion.library` on PCs without
Amiga custom chips. Leave it out on real Amigas.

In the same checkout, use `amigadev/crosstools:m68k-amigaos`.
Omit `PPC_HANDOFF_DIR` for a preflight-only build.

```sh
cmake -S . -B build -DM68K_CRT=custom -DCMAKE_BUILD_TYPE=Release \
    -DPPC_HANDOFF_DIR="$PWD/build-ppc" -DCMAKE_INSTALL_PREFIX="$PWD/install"
cmake --build build --parallel --target install
```

Licensed under MPL-2.0.
