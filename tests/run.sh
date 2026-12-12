#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
set -eu

cd "$(dirname "$0")/.."
temp=$(mktemp -d)
trap 'rm -f "$temp/loader-test"; rmdir "$temp"' EXIT

"${CC:-cc}" -std=c17 -Wall -Wextra -Werror -Iinclude/private \
    src/layout.c src/elf.c src/hunk.c src/memory.c tests/loader.c -o "$temp/loader-test"
"$temp/loader-test"
