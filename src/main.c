// SPDX-License-Identifier: MPL-2.0
#include "bytes.h"
#include "loader.h"
#include <exec/execbase.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <stdlib.h>
#include <string.h>

static const char version[] __attribute__((used)) = VERSION_STRING;

static bool readModule(struct Module* module)
{
    FILE* file = fopen(module->path, "rb");

    if (!file) {
        return false;
    }

    bool ok = false;

    if (!fseek(file, 0, SEEK_END)) {
        long size = ftell(file);

        if (size > 0 && !fseek(file, 0, SEEK_SET)) {
            module->size = (size_t)size;
            module->bytes = malloc(module->size);
            ok = module->bytes && fread(module->bytes, 1, module->size, file) == module->size;
        }
    }

    fclose(file);
    return ok;
}

static bool loadModule(struct Module* module)
{
    if (module->size >= 4 && !memcmp(module->bytes, "\x00\x00\x03\xf3", 4)) {
        return loadHunk(module);
    }

    if (module->size >= 4 && !memcmp(module->bytes, "\177ELF", 4)) {
        return loadElf(module);
    }

    return loadData(module);
}

static bool measure(struct Layout* layout)
{
    size_t entries = 0;
    struct Module* module = layout->kernel;

    while (module) {
        module->memory = &layout->memory;
        bool kernel = module == layout->kernel;
        if (!readModule(module) || !(kernel ? loadElf(module) : loadModule(module))) {
            printf("Cannot size %s\n", module->path);
            return false;
        }

        ++entries;
        module = kernel ? layout->first : module->next;
    }

    return planMemory(&layout->memory, entries);
}

static bool discoverChipMemory(struct BootArea* area)
{
    bool found = false;

    Forbid();
    for (struct MemHeader* header = (struct MemHeader*)SysBase->MemList.lh_Head; header->mh_Node.ln_Succ;
         header = (struct MemHeader*)header->mh_Node.ln_Succ) {
        if ((header->mh_Attributes & MEMF_CHIP) &&
            setChipMemory(area, (uintptr_t)header->mh_Lower, (uintptr_t)header->mh_Upper)) {
            found = true;
            break;
        }
    }
    Permit();

    return found;
}

static bool stage(struct Layout* layout, const char* command_line)
{
    struct Module* kernel = layout->kernel;
    struct Kernel symbols;

    if (!loadKernel(kernel, &symbols)) {
        printf("Cannot load Classic kernel or resolve its boot symbols in %s\n", kernel->path);
        return false;
    }

    if (!discoverChipMemory(symbols.boot_area)) {
        puts("Cannot find the Classic low Chip RAM bank");
        return false;
    }

    uint32_t eclock = SysBase->ex_EClockFrequency;
    if (!prepareBootArea(&symbols, eclock, command_line)) {
        puts("Invalid E-clock frequency or kernel command line");
        return false;
    }

    unsigned long relocations = kernel->image.relocations;

    printf("PowerPC kernel at %p, entry %p\n", (void*)kernel->image.start, (void*)kernel->image.entry);
    printf("Boot area %p, reset vector %p (%lu bytes)\n", (void*)symbols.boot_area, (void*)symbols.reset_vector,
        (unsigned long)symbols.reset_size);
    printf("Kernel relocations: %lu\n", relocations);
    printf("E-clock: %lu Hz, command line: %s\n", (unsigned long)eclock, command_line);
    printf("Chip RAM: %08lx..%08lx\n", (unsigned long)read32(symbols.boot_area->chip_low),
        (unsigned long)read32(symbols.boot_area->chip_high) - 1);

    unsigned elf = 0;
    unsigned hunk = 0;
    unsigned long hunk_relocations = 0;
    unsigned data = 0;

    for (struct Module* module = layout->first; module; module = module->next) {
        if (!loadModule(module)) {
            printf("Cannot load %s\n", module->path);
            return false;
        }

        switch (module->image.format) {
            case IMAGE_ELF:
                relocations += module->image.relocations;
                ++elf;
                break;
            case IMAGE_HUNK:
                hunk_relocations += module->image.relocations;
                ++hunk;
                break;
            case IMAGE_DATA:
                ++data;
                break;
        }
    }

    const struct BootMemory* memory = &layout->memory;
    if (!prepareModules(layout, symbols.boot_area) || !finishMemory(memory, &symbols)) {
        puts("Cannot prepare the Classic memory layout");
        return false;
    }

    printf("Text %lu KiB, read-only %lu KiB, data %lu KiB\n", (unsigned long)memory->text.capacity / 1024,
        (unsigned long)memory->rodata.capacity / 1024, (unsigned long)memory->data.capacity / 1024);
    printf("Loaded %u modules (%u ELF, %u HUNK, %u data).\n", elf + hunk + data, elf, hunk, data);
    printf("Classic module table at %p including kernel.\n", (void*)layout->table);
    printf("Applied %lu PowerPC and %lu 68k relocations.\n", relocations, hunk_relocations);
    return true;
}

int main(int argc, char** argv)
{
    if (argc < 2 || argc > 4) {
        puts("Usage: Emu68BootOS4 <KickLayout> [label [command-line]]");
        return 20;
    }

    const char* label = argc >= 3 ? argv[2] : "Default";
    const char* command_line = argc == 4 ? argv[3] : "";
    FILE* file = fopen(argv[1], "r");

    if (!file) {
        printf("Cannot open %s\n", argv[1]);
        return 20;
    }

    struct Layout layout = {0};
    bool valid = readLayout(file, label, &layout);
    fclose(file);

    if (!valid) {
        printf("Invalid or missing configuration '%s' in %s\n", label, argv[1]);
    } else {
        printf("Emu68BootOS4 checking %s\n", label);
        valid = measure(&layout);
        if (valid) {
            uint32_t size = layout.memory.bytes;
            void* block = AllocMem(size, MEMF_FAST | MEMF_PUBLIC | MEMF_CLEAR);
            if (block) {
                valid = bindMemory(&layout.memory, block, size) && stage(&layout, command_line);
                FreeMem(block, size);
            } else {
                printf("Cannot reserve %lu bytes of Fast RAM\n", (unsigned long)size);
                valid = false;
            }
        }
    }

    freeLayout(&layout);

    if (valid) {
        puts("Preflight passed. No PPC handoff performed.");
    }

    return valid ? 0 : 20;
}
