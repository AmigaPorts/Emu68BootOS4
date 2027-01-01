// SPDX-License-Identifier: MPL-2.0
#include "bytes.h"
#include "loader.h"
#include <stdlib.h>
#include <string.h>

enum {
    HUNK_CODE = 1001,
    HUNK_DATA = 1002,
    HUNK_BSS = 1003,
    HUNK_RELOC32 = 1004,
    HUNK_SYMBOL = 1008,
    HUNK_END = 1010,
    HUNK_HEADER = 1011,
    HUNK_DREL32 = 1015,
    HUNK_RELOC32SHORT = 1020,
    HUNK_ALIGNMENT = 32
};

struct Input {
    const uint8_t* next;
    size_t left;
};

struct Hunk {
    uint32_t offset;
    uint32_t size;
};

static bool take(struct Input* input, unsigned width, uint32_t* value)
{
    if (input->left < width) {
        return false;
    }

    *value = width == 2 ? read16(input->next) : read32(input->next);
    input->next += width;
    input->left -= width;
    return true;
}

static bool relocate(struct Input* input, unsigned width, const struct Hunk* hunks, uint32_t count,
    const struct Hunk* source, struct Image* image)
{
    size_t before = input->left;

    for (;;) {
        uint32_t entries;
        if (!take(input, width, &entries)) {
            return false;
        }

        if (!entries) {
            break;
        }

        uint32_t target;
        if (!take(input, width, &target) || target >= count || source->size < 4) {
            return false;
        }

        uint32_t base = (uint32_t)(uintptr_t)(image->start + hunks[target].offset);

        for (uint32_t i = 0; i < entries; ++i) {
            uint32_t offset;
            if (!take(input, width, &offset) || offset > source->size - 4) {
                return false;
            }

            uint8_t* location = image->start + source->offset + offset;
            write32(location, read32(location) + base);
            ++image->relocations;
        }
    }

    // Short relocation groups share a single longword boundary at the end.
    uint32_t padding;
    return !((before - input->left) & 2) || take(input, 2, &padding);
}

static bool skipSymbols(struct Input* input)
{
    // LoadSeg symbol records contain a padded name and one value.
    // They describe the hunk and occupy no space in its loaded image.
    uint32_t words;
    while (take(input, 4, &words)) {
        if (!words) {
            return true;
        }

        if (words >= input->left / 4) {
            return false;
        }

        size_t bytes = ((size_t)words + 1) * 4;
        input->next += bytes;
        input->left -= bytes;
    }

    return false;
}

static bool unpack(
    struct Input* input, struct Hunk* hunks, uint32_t count, struct Image* image, struct BootMemory* memory)
{
    // One writable range per Classic module. Relocate directly into that
    // range, without AmigaDOS segment links between the aligned payloads.
    const uint32_t mask = HUNK_ALIGNMENT - 1;

    for (uint32_t i = 0; i < count; ++i) {
        uint32_t words;
        if (!take(input, 4, &words) || words > (UINT32_MAX - mask - image->size) / 4) {
            return false;
        }

        hunks[i].offset = image->size;
        hunks[i].size = words * 4;
        image->size += (hunks[i].size + mask) & ~mask;
    }

    if (!placeImage(memory, image, HUNK_ALIGNMENT)) {
        return false;
    }
    if (!image->start) {
        return true;
    }

    for (uint32_t i = 0; i < count; ++i) {
        uint32_t type;
        uint32_t words;

        if (!take(input, 4, &type) || !take(input, 4, &words) || words > hunks[i].size / 4) {
            return false;
        }

        if (type == HUNK_CODE || type == HUNK_DATA) {
            size_t bytes = words * 4;
            if (input->left < bytes) {
                return false;
            }

            memcpy(image->start + hunks[i].offset, input->next, bytes);
            input->next += bytes;
            input->left -= bytes;
        } else if (type != HUNK_BSS) {
            return false;
        }

        for (;;) {
            if (!take(input, 4, &type)) {
                return false;
            }

            if (type == HUNK_END) {
                break;
            }

            if (type == HUNK_SYMBOL) {
                if (!skipSymbols(input)) {
                    return false;
                }

                continue;
            }

            // Executables also use the historical DREL32 number for RELOC32SHORT.
            if (type != HUNK_RELOC32 && type != HUNK_DREL32 && type != HUNK_RELOC32SHORT) {
                return false;
            }

            if (!relocate(input, type == HUNK_RELOC32 ? 4 : 2, hunks, count, &hunks[i], image)) {
                return false;
            }
        }
    }

    return !input->left;
}

bool loadHunk(struct Module* module)
{
    const uint8_t* header = module->bytes;
    if (module->image.start || !header || module->size < 20 || read32(header) != HUNK_HEADER || read32(header + 4) ||
        read32(header + 12)) {
        return false;
    }

    uint32_t count = read32(header + 8);
    struct Input input = {header + 20, module->size - 20};

    // Each segment needs a size, a type, a payload length and an END.
    if (!count || read32(header + 16) != count - 1 || count > input.left / 16) {
        return false;
    }

    struct Hunk* hunks = calloc(count, sizeof(*hunks));
    if (!hunks) {
        return false;
    }

    struct Image image = {.format = IMAGE_HUNK};
    bool valid = unpack(&input, hunks, count, &image, module->memory);
    free(hunks);

    if (!valid) {
        free(image.allocation);
        return false;
    }

    module->image = image;
    return true;
}
