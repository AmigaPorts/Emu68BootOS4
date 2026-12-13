// SPDX-License-Identifier: MPL-2.0
#include "bytes.h"
#include "loader.h"
#include <assert.h>
#include <proto/devicetree.h>
#include <string.h>

struct Node {
    const char* name;
    struct Node* parent;
    struct Node* child;
    struct Node* sibling;
};

static struct Node root = {.name = ""};
static struct Node second = {.name = "b", .parent = &root};
static struct Node first = {.name = "a", .parent = &root, .sibling = &second};
static struct Node nested = {.name = "c", .parent = &first};
static unsigned opens, closes;
static unsigned empty, binary;
static unsigned length = 3;
static const unsigned char* value = (const unsigned char*)"a\0b";

APTR DT_OpenKey(CONST_STRPTR path)
{
    assert(!strcmp((const char*)path, "/"));
    ++opens;
    return &root;
}

void DT_CloseKey(APTR key)
{
    assert(key == &root);
    ++closes;
}

APTR DT_GetParent(APTR key)
{
    return ((struct Node*)key)->parent;
}

APTR getChild(APTR base, APTR key, APTR previous)
{
    assert(base == &root);
    return previous ? ((struct Node*)previous)->sibling : ((struct Node*)key)->child;
}

APTR DT_GetProperty(APTR key, APTR previous)
{
    if (key != &first || previous == &binary) {
        return NULL;
    }

    return previous ? &binary : &empty;
}

CONST_STRPTR DT_GetKeyName(APTR key)
{
    return (CONST_STRPTR)((struct Node*)key)->name;
}

CONST_STRPTR DT_GetPropName(APTR property)
{
    return (CONST_STRPTR)(property == &binary ? "data" : "flag");
}

const void* DT_GetPropValue(APTR property)
{
    return property == &binary ? value : NULL;
}

unsigned DT_GetPropLen(APTR property)
{
    return property == &binary ? length : 0;
}

int main(void)
{
    root.child = &first;
    first.child = &nested;
    struct Layout layout = {0};
    FILE* file = tmpfile();
    assert(file);
    fputs("LABEL Test\nEXEC kernel\nMODULE UT0:DeviceTree.Resource.kmod\n", file);
    rewind(file);
    assert(readLayout(file, "Test", &layout));
    fclose(file);
    assert(needsDeviceTree(&layout));
    assert(!appendDeviceTree(&layout, NULL));
    assert(appendDeviceTree(&layout, &root));
    assert(!needsDeviceTree(&layout));
    assert(opens == 1 && closes == 1);

    struct Module* module = layout.first->next;
    assert(module && !strcmp(module->path, "emu68.dtb") && module->data_only);

    // Independent wire representation. The PPC parser prepends siblings and
    // properties, so the flattened order must be b,a and data,flag.
    static const uint32_t words[] = {0xd00dfeed, 146, 56, 136, 40, 17, 16, 0, 10, 80, 0, 0, 0, 0, 1, 0, 1, 0x62000000,
        2, 1, 0x61000000, 3, 3, 5, 0x61006200, 3, 0, 0, 1, 0x63000000, 2, 2, 2, 9};

    assert(module->size == sizeof(words) + 10);
    for (size_t i = 0; i < sizeof(words) / 4; ++i) {
        assert(read32(module->bytes + i * 4) == words[i]);
    }
    assert(!memcmp(module->bytes + sizeof(words), "flag\0data", 10));
    freeLayout(&layout);

    file = tmpfile();
    assert(file);
    fputs("LABEL Test\nEXEC kernel\nMODULE SYS:Settings/emu68.dtb\nMODULE devicetree.resource.kmod", file);
    rewind(file);
    assert(readLayout(file, "Test", &layout));
    fclose(file);
    assert(!needsDeviceTree(&layout));

    length = UINT32_MAX;
    assert(!appendDeviceTree(&layout, &root));
    length = 3;
    value = NULL;
    assert(!appendDeviceTree(&layout, &root));
    assert(opens == 3 && closes == 3);
    freeLayout(&layout);
    return 0;
}
