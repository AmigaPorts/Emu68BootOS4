// SPDX-License-Identifier: MPL-2.0
#include "bytes.h"
#include "cd.h"
#include "iso.h"
#include <exec/execbase.h>
#include <exec/memory.h>
#include <proto/exec.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const char version[] __attribute__((used)) = VERSION_STRING;

static bool readModule(struct Module* module, const char* cd, bool external)
{
    if (module->data_only || module->bytes) {
        return module->bytes && module->size;
    }

    FILE* file = cd ? openCdFile(cd, module->path, external) : fopen(module->path, "rb");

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
    if (module->data_only) {
        return loadData(module);
    }

    if (module->size >= 4 && !memcmp(module->bytes, "\x00\x00\x03\xf3", 4)) {
        return loadHunk(module);
    }

    if (module->size >= 4 && !memcmp(module->bytes, "\177ELF", 4)) {
        return loadElf(module);
    }

    return loadData(module);
}

static bool measure(struct Layout* layout, const char* cd, bool external)
{
    size_t entries = 0;
    struct Module* module = layout->kernel;

    while (module) {
        module->memory = &layout->memory;
        bool kernel = module == layout->kernel;
        if (!readModule(module, cd, external) ||
            !(kernel ? loadElf(module) : loadModule(module))) {
            printf("Cannot size %s\n", module->path);
            return false;
        }

        ++entries;
        module = kernel ? layout->first : module->next;
    }

    layout->memory.classic_boot_bank = classicBootBankRequired(layout->kernel);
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

static bool reserveFastBank(const struct BootMemory* memory, struct FastBank* bank, bool lowOnly)
{
    const UWORD required = MEMF_FAST | MEMF_PUBLIC;
    bool reserved = false;

    Forbid();
    for (struct MemHeader* header = (struct MemHeader*)SysBase->MemList.lh_Head; header->mh_Node.ln_Succ && !reserved;
         header = (struct MemHeader*)header->mh_Node.ln_Succ) {
        if ((header->mh_Attributes & required) != required) {
            continue;
        }

        for (struct MemChunk* chunk = header->mh_First; chunk; chunk = chunk->mc_Next) {
            uint32_t lower = (uintptr_t)chunk;
            if (lowOnly && lower >= 0x10000000U) {
                continue;
            }

            if (chunk->mc_Bytes <= UINT32_MAX - lower && planFastBank(memory, lower, lower + chunk->mc_Bytes, bank) &&
                AllocAbs(bank->upper - bank->lower, (APTR)bank->lower)) {
                reserved = true;
                break;
            }
        }
    }
    Permit();

    return reserved;
}

static bool stage(struct Layout* layout, const struct FastBank* bank, const char* command_line, uint8_t** resetVector)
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

    write32(symbols.boot_area->kernel_memory_size, bank->kernel_size);
    write32(symbols.boot_area->page_size, bank->page_size);

    printf("Fast RAM: %08lx..%08lx, kernel %lu KiB, paging %lu KiB\n", (unsigned long)bank->lower,
        (unsigned long)bank->upper - 1, (unsigned long)bank->kernel_size / 1024, (unsigned long)bank->page_size / 1024);
    printf("Text %lu KiB, read-only %lu KiB, data %lu KiB\n", (unsigned long)memory->text.capacity / 1024,
        (unsigned long)memory->rodata.capacity / 1024, (unsigned long)memory->data.capacity / 1024);
    printf("Loaded %u modules (%u ELF, %u HUNK, %u data).\n", elf + hunk + data, elf, hunk, data);
    printf("Classic module table at %p including kernel.\n", (void*)layout->table);
    printf("Applied %lu PowerPC and %lu 68k relocations.\n", relocations, hunk_relocations);
    *resetVector = symbols.reset_vector;
    return true;
}

int main(int argc, char** argv)
{
    bool boot = argc > 1 && !strcmp(argv[1], "--boot");

    if (boot) {
#ifdef ENABLE_PPC_HANDOFF
        ++argv;
        --argc;
#else
        puts("This build supports preflight only. Rebuild with PPC_HANDOFF_DIR to boot.");
        return 20;
#endif
    }

    const char* iso = NULL;
    if (argc >= 2 && !strcmp(argv[1], "--iso")) {
        if (argc == 2) {
            puts("Missing ISO filename");
            return 20;
        }
        iso = argv[2];
        argc -= 2;
        argv += 2;
    }

    const char* cd = NULL;
    if (!iso && argc >= 2 && !strcmp(argv[1], "--cd")) {
        if (argc < 4) {
            puts("Specify the CD device and the Classic KickLayout for this machine");
            return 20;
        }
        cd = argv[2];
        argc -= 2;
        argv += 2;
    }

    if ((!iso && argc < 2) || argc > 4) {
        puts("Usage: Emu68BootOS4 [--boot] <KickLayout> [label [command-line]]");
        puts("       Emu68BootOS4 [--boot] --cd CD0: <KickLayout> [label [command-line]]");
        puts("       Emu68BootOS4 [--boot] --iso image [KickLayout [label [command-line]]]");
        return 20;
    }

    const char* path = argc >= 2 ? argv[1] : "Kickstart/KickLayout-A4000";
    const char* label = argc >= 3 ? argv[2] : "Default";
    const char* command_line = argc == 4 ? argv[3] : (cd ? "AllowBasepageAccess" : "");
    bool external = cd && strchr(path, ':') && strncasecmp(path, "C:", 2) && strncasecmp(path, "SYS:", 4) &&
        strncasecmp(path, cd, strlen(cd));
    FILE* file = cd ? openCdFile(cd, path, external) : fopen(iso ? iso : path, "rb");

    if (!file) {
        printf("Cannot open %s\n", iso ? iso : path);
        return 20;
    }

    struct Layout layout = {0};
    bool valid = iso ? readIsoLayout(file, path, label, &layout) : readLayout(file, label, &layout);
    fclose(file);

    if (!valid) {
        printf("Cannot load configuration '%s' in %s\n", label, path);
    } else if (cd && !prepareCdBoot(cd, &layout)) {
        valid = false;
#ifdef ENABLE_PPC_HANDOFF
    } else if (boot && !openPowerPC()) {
        puts("Cannot open powerpc.library v15 or later");
        valid = false;
#endif
    } else if (needsDeviceTree(&layout) && !appendDeviceTree(&layout, OpenResource("devicetree.resource"))) {
        puts("Cannot prepare emu68.dtb from devicetree.resource");
        valid = false;
    } else {
        printf("Emu68BootOS4 checking %s\n", label);
        valid = measure(&layout, cd, external);
        if (valid) {
            struct FastBank bank;
            bool low = layout.memory.classic_boot_bank && reserveFastBank(&layout.memory, &bank, true);
            if (low || reserveFastBank(&layout.memory, &bank, false)) {
                uint32_t payload = bank.upper - bank.text - bank.kernel_size - bank.page_size;
                memset((void*)bank.text, 0, payload);
                uint8_t* resetVector;
                valid = bindMemory(&layout.memory, (void*)bank.text, payload) &&
                    stage(&layout, &bank, command_line, &resetVector);

#ifdef ENABLE_PPC_HANDOFF
                if (valid && boot) {
                    startPowerPC(resetVector);
                    valid = false;
                }
#endif

                FreeMem((APTR)bank.lower, bank.upper - bank.lower);
            } else {
                puts("No contiguous Fast RAM bank fits the Classic memory layout");
                valid = false;
            }
        }
    }

    freeLayout(&layout);

#ifdef ENABLE_PPC_HANDOFF
    if (boot) {
        closePowerPC();
    }
#endif

    if (valid) {
        puts("Preflight passed. No PPC handoff performed.");
    }

    return valid ? 0 : 20;
}
