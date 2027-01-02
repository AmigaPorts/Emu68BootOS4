#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
set -eu

cd "$(dirname "$0")/.."
temp=$(mktemp -d)
trap 'rm -rf -- "$temp"' EXIT

"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -Iinclude/private \
    src/layout.c src/elf.c src/hunk.c src/memory.c tests/loader.c -o "$temp/loader-test"
"$temp/loader-test"

"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -Iinclude/private -Itests/include \
    src/layout.c src/memory.c src/tree.c tests/tree.c -o "$temp/tree-test"
"$temp/tree-test"

"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -Iinclude/private \
    src/layout.c src/memory.c src/iso.c tests/iso.c -o "$temp/iso-test"
"$temp/iso-test"

"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -Iinclude/private \
    src/layout.c src/memory.c src/cd.c tests/cd.c -o "$temp/cd-test"
(
    cp examples/KickLayout-CD "$temp/UT0:KickLayout-CD"
    cp examples/q35-cd/diskboot.config "$temp/UT0:diskboot.config"
    cd "$temp"
    mkdir -p CD0:System/Kickstart CD0:System/C CD0:System/S CD0:S CD0:Installation-Support
    touch CD0:S/Startup-Sequence CD0:System/S/Startup-Sequence CD0:System/S/User-Startup \
        CD0:Installation-Support/startprefs.bat CD0:AmigaOS4.1-Installation
    printf k >CD0:System/Kickstart/kernel
    printf i >CD0:System/KickLayout-CD
    printf s >SYS:KickLayout-CD
    printf c >C:KickLayout-CD
    printf d >SDH1:KickLayout-CD
    printf a >CD0:System/C/ATA3.driver
    printf s >UT0:sata.device.kmod
    ./cd-test
)
