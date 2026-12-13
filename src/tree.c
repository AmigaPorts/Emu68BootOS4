// SPDX-License-Identifier: MPL-2.0
#include "bytes.h"
#include "loader.h"

#define __NOLIBBASE__
#include <proto/devicetree.h>
#include <stdlib.h>
#include <string.h>

enum {
    FDT_BEGIN_NODE = 1,
    FDT_END_NODE = 2,
    FDT_PROP = 3,
    FDT_END = 9,
    HEADER_SIZE = 40,
    STRUCTURE_OFFSET = HEADER_SIZE + 16 // Empty reservation map, as on the Emu68 board.
};

struct Tree {
    uint8_t* end;
    uint32_t structure;
    uint32_t names;
    uint32_t structure_limit;
    uint32_t names_limit;
};

// Both resources prepend children and properties when parsing. Emit the
// structure backwards to preserve their public iteration order on OS4.
static bool emit(struct Tree* tree, uint32_t token, const char* name, const void* value, uint32_t length)
{
    uint32_t header = token == FDT_PROP ? 12 : 4;
    uint32_t space = tree->structure_limit - tree->structure;
    if (header > space || length > space - header || (length && !value)) {
        return false;
    }

    uint32_t offset = tree->names;
    if (token == FDT_PROP) {
        if (!name || !*name) {
            return false;
        }

        size_t bytes = strlen(name) + 1;
        if (bytes > tree->names_limit - offset) {
            return false;
        }

        if (tree->end) {
            memcpy(tree->end + offset, name, bytes);
        }
        tree->names += bytes;
    }

    tree->structure += header + ((length + 3) & ~3U);
    if (tree->end) {
        uint8_t* entry = tree->end - tree->structure;
        write32(entry, token);
        if (token == FDT_PROP) {
            write32(entry + 4, length);
            write32(entry + 8, offset);
        }

        if (length) {
            memcpy(entry + header, value, length);
        }
    }

    return true;
}

static bool walk(struct Tree* tree, APTR DeviceTreeBase, APTR root)
{
    if (!emit(tree, FDT_END, NULL, NULL, 0)) {
        return false;
    }

    // Use the resource's parent links instead of consuming the CLI stack.
    APTR key = root;
    APTR previous = NULL;
    while (key) {
        if (!previous && !emit(tree, FDT_END_NODE, NULL, NULL, 0)) {
            return false;
        }

        APTR child = DT_GetChild(key, previous);
        if (child) {
            previous = NULL;
            key = child;
            continue;
        }

        APTR property = NULL;
        while ((property = DT_GetProperty(key, property))) {
            const char* name = (const char*)DT_GetPropName(property);
            if (!emit(tree, FDT_PROP, name, DT_GetPropValue(property), DT_GetPropLen(property))) {
                return false;
            }
        }

        const char* name = (const char*)DT_GetKeyName(key);
        if (!name || ((key == root) != (*name == 0)) || !emit(tree, FDT_BEGIN_NODE, NULL, name, strlen(name) + 1)) {
            return false;
        }

        if (key == root) {
            return true;
        }

        previous = key;
        key = DT_GetParent(key);
    }

    return false;
}

bool appendDeviceTree(struct Layout* layout, APTR DeviceTreeBase)
{
    if (!DeviceTreeBase) {
        return false;
    }

    APTR root = DT_OpenKey((CONST_STRPTR) "/");
    if (!root) {
        return false;
    }

    struct Tree size = {.structure_limit = UINT32_MAX & ~3U, .names_limit = UINT32_MAX};
    bool ok = false;

    if (walk(&size, DeviceTreeBase, root) && size.structure <= UINT32_MAX - STRUCTURE_OFFSET &&
        size.names <= UINT32_MAX - STRUCTURE_OFFSET - size.structure) {
        uint32_t strings = STRUCTURE_OFFSET + size.structure;
        uint32_t total = strings + size.names;
        uint8_t* blob = calloc(1, total);

        if (blob) {
            struct Tree tree = {.end = blob + strings, .structure_limit = size.structure, .names_limit = size.names};

            if (walk(&tree, DeviceTreeBase, root) && tree.structure == size.structure && tree.names == size.names) {
                write32(blob, 0xd00dfeed);
                write32(blob + 4, total);
                write32(blob + 8, STRUCTURE_OFFSET);
                write32(blob + 12, strings);
                write32(blob + 16, HEADER_SIZE);
                write32(blob + 20, 17);
                write32(blob + 24, 16);
                write32(blob + 32, tree.names);
                write32(blob + 36, tree.structure);
                ok = appendDataModule(layout, "emu68.dtb", blob, total);
            }

            free(blob);
        }
    }

    DT_CloseKey(root);
    return ok;
}
