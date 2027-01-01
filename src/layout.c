// SPDX-License-Identifier: MPL-2.0
#include "bytes.h"
#include "iso.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

_Static_assert(sizeof(struct BootModule) == 230, "Classic module table stride");

static bool describeModule(struct BootModule* entry, const struct Module* module)
{
    const struct Image* image = &module->image;
    size_t length = strlen(module->path);

    if (!length || length >= sizeof(entry->name) || !image->start || !image->size || image->text_size > image->size ||
        image->rodata_size > image->size - image->text_size) {
        return false;
    }

    uint32_t data_offset = image->text_size + image->rodata_size;

    if ((image->rodata_size && !image->rodata) || (image->size > data_offset && !image->data)) {
        return false;
    }

    memcpy(entry->name, module->path, length + 1);
    write16(entry->flags, image->format);
    if (image->text_size) {
        write32(entry->text, (uint32_t)(uintptr_t)image->start);
        write32(entry->text_size, image->text_size);
    }

    if (image->rodata_size) {
        write32(entry->rodata, (uint32_t)(uintptr_t)image->rodata);
        write32(entry->rodata_size, image->rodata_size);
    }

    if (image->size > data_offset) {
        write32(entry->data, (uint32_t)(uintptr_t)image->data);
        write32(entry->data_size, image->size - data_offset);
    }

    return true;
}

bool prepareModules(struct Layout* layout, struct BootArea* area)
{
    if (!area || !layout->kernel || layout->table) {
        return false;
    }

    // Include EXEC and leave one zero entry after the last MODULE.
    size_t count = 1;
    for (const struct Module* module = layout->first; module; module = module->next) {
        if (++count >= UINT32_MAX / sizeof(struct BootModule)) {
            return false;
        }
    }

    uint32_t previous = layout->memory.data.used;
    struct BootModule* table = reserveTable(&layout->memory, count);
    if (!table) {
        return false;
    }

    size_t index = 0;
    const struct Module* module = layout->kernel;
    while (module) {
        if (!describeModule(&table[index], module)) {
            layout->memory.data.used = previous;
            return false;
        }

        ++index;
        module = module == layout->kernel ? layout->first : module->next;
    }

    layout->table = table;
    write32(area->kernel_module_list, (uint32_t)(uintptr_t)table);
    write32(area->module_array, (uint32_t)(uintptr_t)table);
    write32(area->module_count, count);
    return true;
}

static struct Module* newModule(const char* path)
{
    size_t length = strlen(path) + 1;
    struct Module* module = calloc(1, sizeof(*module) + length);

    if (module) {
        memcpy(module->path, path, length);
    }

    return module;
}

static const char* moduleName(const char* path)
{
    const char* name = path;

    for (; *path; ++path) {
        if (*path == '/' || *path == ':') {
            name = path + 1;
        }
    }

    return name;
}

bool needsDeviceTree(const struct Layout* layout)
{
    bool requested = false;

    for (const struct Module* module = layout->first; module; module = module->next) {
        const char* name = moduleName(module->path);
        if (!strcasecmp(name, "emu68.dtb")) {
            return false;
        }

        if (!strcasecmp(name, "devicetree.resource.kmod")) {
            requested = true;
        }
    }

    return requested;
}

bool appendDataModule(struct Layout* layout, const char* name, const void* bytes, size_t size)
{
    if (!layout || !layout->kernel || layout->kernel->memory || layout->table || !name || !*name ||
        moduleName(name) != name || !bytes || !size) {
        return false;
    }

    size_t length = strlen(name);
    if (length >= sizeof(layout->table->name) || size > UINT32_MAX - length - DATA_OVERHEAD ||
        !strcasecmp(moduleName(layout->kernel->path), name)) {
        return false;
    }

    // Classic data Residents are looked up by file part, regardless of volume.
    struct Module** tail = &layout->first;
    while (*tail) {
        if (!strcasecmp(moduleName((*tail)->path), name)) {
            return false;
        }

        tail = &(*tail)->next;
    }

    struct Module* module = newModule(name);
    if (!module) {
        return false;
    }

    module->bytes = malloc(size);
    if (!module->bytes) {
        free(module);
        return false;
    }

    memcpy(module->bytes, bytes, size);
    module->size = size;
    module->data_only = true;
    *tail = module;
    return true;
}

void freeLayout(struct Layout* layout)
{
    struct Module* module = layout->first;

    if (layout->kernel) {
        layout->kernel->next = module;
        module = layout->kernel;
    }

    while (module) {
        struct Module* next = module->next;

        free(module->image.allocation);
        free(module->bytes);
        free(module);
        module = next;
    }

    *layout = (struct Layout){0};
}

bool readLayout(FILE* file, const char* label, struct Layout* layout)
{
    return readLayoutRange(file, SIZE_MAX, label, layout);
}

bool readLayoutRange(FILE* file, size_t bytes, const char* label, struct Layout* layout)
{
    struct Module** tail = &layout->first;
    bool selected = false;
    bool found = false;
    char line[1024];

    while (bytes) {
        size_t used = 0;
        while (bytes) {
            int c = fgetc(file);
            if (c == EOF) {
                if (ferror(file) || (bytes != SIZE_MAX)) {
                    return false;
                }
                bytes = 0;
                break;
            }
            if (bytes != SIZE_MAX) {
                --bytes;
            }
            if (c == '\n') {
                break;
            }
            if (!c || used == sizeof(line) - 1) {
                return false;
            }
            line[used++] = (char)c;
        }
        line[used] = 0;

        char* key = line + strspn(line, " \t");

        if (*key == ';') {
            continue;
        }

        key[strcspn(key, ";\r\n")] = 0;
        size_t length = strlen(key);

        while (length && (key[length - 1] == ' ' || key[length - 1] == '\t')) {
            key[--length] = 0;
        }

        if (!length) {
            selected = false;
            continue;
        }

        char* path = key + strcspn(key, " \t");
        if (*path) {
            *path++ = 0;
            path += strspn(path, " \t");
        }

        if (!strcasecmp(key, "LABEL")) {
            selected = !strcasecmp(path, label);
            if (selected && found) {
                return false;
            }
            found |= selected;
            continue;
        }

        if (!selected) {
            continue;
        }

        if (!*path) {
            return false;
        }

        if (!strcasecmp(key, "EXEC")) {
            if (layout->kernel) {
                return false;
            }

            layout->kernel = newModule(path);
            if (!layout->kernel) {
                return false;
            }
        } else if (!strcasecmp(key, "MODULE")) {
            *tail = newModule(path);
            if (!*tail) {
                return false;
            }
            tail = &(*tail)->next;
        } else {
            return false;
        }
    }

    return !ferror(file) && layout->kernel;
}
