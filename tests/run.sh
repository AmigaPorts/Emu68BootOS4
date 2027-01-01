#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
set -eu

cd "$(dirname "$0")/.."
temp=$(mktemp -d)
trap 'rm -f "$temp/loader-test" "$temp/tree-test" "$temp/iso-test"; rmdir "$temp"' EXIT

"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -Iinclude/private \
    src/layout.c src/elf.c src/hunk.c src/memory.c tests/loader.c -o "$temp/loader-test"
"$temp/loader-test"

"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -Iinclude/private -Itests/include \
    src/layout.c src/memory.c src/tree.c tests/tree.c -o "$temp/tree-test"
"$temp/tree-test"

"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -Iinclude/private \
    src/layout.c src/memory.c src/iso.c tests/iso.c -o "$temp/iso-test"
"$temp/iso-test"
