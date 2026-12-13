# Emu68BootOS4

A 68k loader in development for AmigaOS 4 Classic on Emu68. It reads a KickLayout,
relocates the PowerPC kernel, ELF modules and 68k HUNK modules
and creates data Residents. It currently returns to the shell before PPC handoff.

Supply your own OS files. From the root of your AmigaOS 4 volume, run
`Emu68BootOS4 Kickstart/KickLayout-A4000 Default`. An optional final argument
sets the kernel command line. Quote it if it contains spaces.

When a layout includes `devicetree.resource.kmod`, the loader stages
`emu68.dtb` from the running 68k `devicetree.resource`. An explicit
`emu68.dtb` module takes precedence.

Build with `amigadev/crosstools:m68k-amigaos`.

```sh
cmake -S . -B build -DM68K_CRT=custom -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PWD/install"
cmake --build build --parallel --target install
```

Licensed under MPL-2.0.
