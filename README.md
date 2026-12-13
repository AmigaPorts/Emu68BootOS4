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

## Build

First build the entry code in `amigadev/crosstools:ppc-amigaos`.

```sh
cmake -S . -B build-ppc -DPPC_CRT=custom -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_TOOLCHAIN_FILE=/opt/ppc-amigaos/lib/ppc-amigaos.cmake
cmake --build build-ppc --target Emu68Handoff_header
```

In the same checkout, use `amigadev/crosstools:m68k-amigaos`.
Omit `PPC_HANDOFF_DIR` for a preflight-only build.

```sh
cmake -S . -B build -DM68K_CRT=custom -DCMAKE_BUILD_TYPE=Release \
    -DPPC_HANDOFF_DIR="$PWD/build-ppc" -DCMAKE_INSTALL_PREFIX="$PWD/install"
cmake --build build --parallel --target install
```

Licensed under MPL-2.0.
