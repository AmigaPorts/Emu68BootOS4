// SPDX-License-Identifier: MPL-2.0
#include "bytes.h"
#include "iso.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { BLOCK = 2048 };

struct Extent {
    uint32_t block;
    uint32_t size;
};

struct Disc {
    FILE* file;
    uint32_t blocks;
    struct Extent root;
    uint8_t sector[BLOCK];
};

static bool readBlock(struct Disc* disc, uint32_t block)
{
    return block < disc->blocks && !fseek(disc->file, block * BLOCK, SEEK_SET) &&
        fread(disc->sector, 1, BLOCK, disc->file) == BLOCK;
}

// Both byte orders of a 733 field must describe the same extent.
static bool volumeNumber(const uint8_t* field, uint32_t* number)
{
    for (unsigned i = 0; i < 4; ++i) {
        if (field[i] != field[7 - i]) {
            return false;
        }
    }

    *number = read32(field + 4);
    return true;
}

static bool extent(const struct Disc* disc, const uint8_t* record, bool directory, struct Extent* entry)
{
    // One contiguous extent on a single volume. No interleaving or extended attributes.
    if (record[0] < 34 || record[1] || (record[25] & 0x86) != (directory ? 2 : 0) || record[26] || record[27] ||
        record[28] != 1 || record[29] || read16(record + 30) != 1 ||
        !volumeNumber(record + 2, &entry->block) || !volumeNumber(record + 10, &entry->size)) {
        return false;
    }

    return entry->size && entry->block < disc->blocks && (entry->size - 1) / BLOCK < disc->blocks - entry->block;
}

static bool openDisc(struct Disc* disc, FILE* file)
{
    if (fseek(file, 0, SEEK_END)) {
        return false;
    }

    long size = ftell(file);
    if (size < 17 * BLOCK || (unsigned long)size > INT32_MAX) {
        return false;
    }

    disc->file = file;
    disc->blocks = size / BLOCK;
    for (uint32_t block = 16; readBlock(disc, block); ++block) {
        const uint8_t* descriptor = disc->sector;
        if (memcmp(descriptor + 1, "CD001\1", 6) || descriptor[0] == 255) {
            return false;
        }

        if (descriptor[0] == 1) {
            uint32_t blocks;
            if (descriptor[128] || descriptor[129] != (BLOCK >> 8) || read16(descriptor + 130) != BLOCK ||
                !volumeNumber(descriptor + 80, &blocks) || blocks <= block || blocks > disc->blocks) {
                return false;
            }

            disc->blocks = blocks;
            return extent(disc, descriptor + 156, true, &disc->root);
        }
    }

    return false;
}

static bool matches(const uint8_t* record, const char* name, size_t length)
{
    const char* id = (const char*)record + 33;
    size_t bytes = record[32];
    const char* version = memchr(id, ';', bytes);
    if (version) {
        bytes = version - id;
        if (bytes && id[bytes - 1] == '.') {
            --bytes;
        }
    }

    if (bytes == length && !strncasecmp(id, name, length)) {
        return true;
    }

    // A mastered disc may also carry the mixed-case module name in Rock Ridge NM.
    unsigned offset = 33 + record[32] + !(record[32] & 1);
    while (offset + 4 <= record[0]) {
        const uint8_t* field = record + offset;
        unsigned size = field[2];
        if (size < 4 || size > record[0] - offset) {
            break;
        }

        if (field[0] == 'N' && field[1] == 'M' && field[3] == 1 && size == length + 5 && !field[4]) {
            return !strncasecmp((const char*)field + 5, name, length);
        }
        offset += size;
    }
    return false;
}

static bool child(struct Disc* disc, struct Extent* entry, const char* name, size_t length, bool directory)
{
    uint32_t remaining = entry->size;
    for (uint32_t block = entry->block; remaining; ++block) {
        if (!readBlock(disc, block)) {
            return false;
        }

        unsigned bytes = remaining < BLOCK ? remaining : BLOCK;
        for (unsigned offset = 0; offset < bytes;) {
            const uint8_t* record = disc->sector + offset;
            unsigned size = record[0];
            if (!size) {
                break;
            }
            if (size < 34 || size > bytes - offset || !record[32] || record[32] > size - 33) {
                return false;
            }

            if (matches(record, name, length)) {
                return extent(disc, record, directory, entry);
            }
            offset += size;
        }
        remaining -= bytes;
    }

    return false;
}

static bool locate(struct Disc* disc, const char* path, struct Extent* entry)
{
    *entry = disc->root;

    // The A1200 layout uses C:ATA3.driver. Resolve the CD's own assigns.
    if (!strncasecmp(path, "SYS:", 4)) {
        path += 4;
    } else if (!strncasecmp(path, "C:", 2)) {
        if (!child(disc, entry, "C", 1, true)) {
            return false;
        }
        path += 2;
    }

    for (;;) {
        size_t length = strcspn(path, "/:");
        if (!length || path[length] == ':' || !child(disc, entry, path, length, path[length] == '/')) {
            return false;
        }

        if (!path[length]) {
            return !fseek(disc->file, entry->block * BLOCK, SEEK_SET);
        }
        path += length + 1;
    }
}

bool readIsoLayout(FILE* file, const char* path, const char* label, struct Layout* layout)
{
    struct Disc* disc = malloc(sizeof(*disc));
    struct Extent entry;
    bool ok = false;

    if (!disc || !openDisc(disc, file)) {
        puts("Cannot read ISO 9660 volume");
        goto done;
    }

    // The Classic install disc assigns SYS: to System before reading KickLayout.
    // Its EXEC and MODULE paths are relative to that directory.
    if (!child(disc, &disc->root, "System", 6, true)) {
        puts("Missing System directory on Classic install CD");
        goto done;
    }

    // Only an explicitly supplied AmigaDOS layout can name drivers outside the disc.
    bool external = strchr(path, ':') != NULL;
    if (external) {
        FILE* config = fopen(path, "r");
        if (!config) {
            goto done;
        }
        bool valid = readLayout(config, label, layout);
        fclose(config);
        if (!valid) {
            goto done;
        }
    } else if (!locate(disc, path, &entry) || !readLayoutRange(file, entry.size, label, layout)) {
        goto done;
    }

    for (struct Module* module = layout->kernel; module;
         module = module == layout->kernel ? layout->first : module->next) {
        if (external && strchr(module->path, ':')) {
            continue;
        }

        if (!locate(disc, module->path, &entry)) {
            printf("Cannot locate %s in ISO\n", module->path);
            goto done;
        }

        module->bytes = malloc(entry.size);
        if (!module->bytes || fread(module->bytes, 1, entry.size, file) != entry.size) {
            printf("Cannot read %s from ISO\n", module->path);
            goto done;
        }
        module->size = entry.size;
    }
    ok = true;

done:
    free(disc);
    return ok;
}
