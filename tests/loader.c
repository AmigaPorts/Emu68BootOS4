// SPDX-License-Identifier: MPL-2.0
#include "loader.h"
#include <assert.h>
#include <stdlib.h>
#include <string.h>

static void checkLayout(const char* text, const char* label, bool valid)
{
    FILE* file = tmpfile();
    assert(file);
    fputs(text, file);
    rewind(file);

    struct Layout layout = {0};
    assert(readLayout(file, label, &layout) == valid);

    if (valid) {
        assert(!strcmp(layout.kernel->path, "My Kernel"));
        assert(!strcmp(layout.first->path, "one"));
        assert(!strcmp(layout.first->next->path, "two"));
        assert(!layout.first->next->next);
    }

    freeLayout(&layout);
    assert(!layout.first && !layout.kernel);
    fclose(file);
}

static void checkExample(const char* path, const char* last_module)
{
    FILE* file = fopen(path, "r");
    assert(file);

    struct Layout layout = {0};
    assert(readLayout(file, "Default", &layout));
    fclose(file);

    // A blank line terminates a label, even between groups of modules.
    assert(!strcmp(layout.kernel->path, "Kickstart/kernel"));
    assert(layout.first && !strcmp(layout.first->path, "Kickstart/petunia.library.kmod"));
    assert(needsDeviceTree(&layout));

    // Both Q35 layouts need the PC interrupt controller before PCI clients.
    const char* const drivers[] = {
        "UT0:interrupt.library.kmod", "UT0:apic.intc.kmod", "UT0:pcie.library.kmod", NULL
    };
    unsigned next = 0;
    const struct Module* last = NULL;
    for (const struct Module* module = layout.first; module; module = module->next) {
        if (drivers[next] && !strcmp(module->path, drivers[next])) {
            ++next;
        }
        last = module;
    }

    assert(!drivers[next]);
    assert(!strcmp(last->path, last_module));
    freeLayout(&layout);
}

static void checkDataModule(void)
{
    struct Layout layout = {0};
    uint8_t bytes[] = {0x7f, 'E', 'L', 'F', 0, 0xff};
    char name[sizeof(layout.table->name) + 1];
    memset(name, 'x', sizeof(name) - 1);
    name[sizeof(name) - 1] = 0;

    assert(!appendDataModule(&layout, "emu68.dtb", bytes, sizeof(bytes)));
    FILE* file = tmpfile();
    assert(file);
    fputs("LABEL Main\nEXEC Kickstart/kernel\nMODULE SYS:Settings\n", file);
    rewind(file);
    assert(readLayout(file, "Main", &layout));
    fclose(file);

    assert(!appendDataModule(NULL, "name", bytes, sizeof(bytes)));
    assert(!appendDataModule(&layout, NULL, bytes, sizeof(bytes)));
    assert(!appendDataModule(&layout, "", bytes, sizeof(bytes)));
    assert(!appendDataModule(&layout, name, bytes, sizeof(bytes)));
    assert(!appendDataModule(&layout, "volume:name", bytes, sizeof(bytes)));
    assert(!appendDataModule(&layout, "dir/name", bytes, sizeof(bytes)));
    assert(!appendDataModule(&layout, "Kernel", bytes, sizeof(bytes)));
    assert(!appendDataModule(&layout, "settings", bytes, sizeof(bytes)));
    assert(!appendDataModule(&layout, "name", NULL, sizeof(bytes)));
    assert(!appendDataModule(&layout, "name", bytes, 0));
    assert(!appendDataModule(&layout, "name", bytes, UINT32_MAX));
    assert(!layout.first->next && !layout.first->data_only);

    assert(appendDataModule(&layout, "emu68.dtb", bytes, sizeof(bytes)));
    struct Module* tree = layout.first->next;
    assert(tree && tree->data_only && !strcmp(tree->path, "emu68.dtb"));
    assert(tree->size == sizeof(bytes) && !memcmp(tree->bytes, bytes, sizeof(bytes)));
    bytes[0] = 0;
    assert(tree->bytes[0] == 0x7f);
    assert(!appendDataModule(&layout, "EMU68.DTB", bytes, sizeof(bytes)));
    layout.kernel->memory = &layout.memory;
    assert(!appendDataModule(&layout, "late", bytes, sizeof(bytes)));
    assert(!tree->next);
    freeLayout(&layout);
    assert(!layout.kernel && !layout.first);
}

static void put32(uint8_t* p, uint32_t value)
{
    p[0] = value >> 24;
    p[1] = value >> 16;
    p[2] = value >> 8;
    p[3] = value;
}

static uint32_t get32(const uint8_t* p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void checkModules(void)
{
    FILE* file = tmpfile();
    assert(file);
    fputs("LABEL Main\nEXEC Kickstart/kernel\nMODULE board.card\nMODULE settings", file);
    rewind(file);

    struct Layout layout = {0};
    assert(readLayout(file, "Main", &layout));
    fclose(file);

    struct BootArea area = {0};
    uint8_t bytes[64] = {0};
    uint8_t table[230 * 4] = {0};
    layout.memory.data = (struct Region){.start = table, .capacity = sizeof(table)};
    uint32_t base = (uint32_t)(uintptr_t)bytes;
    layout.kernel->image = (struct Image){
        .start = bytes, .rodata = bytes + 12, .data = bytes + 20, .size = 24, .text_size = 12, .rodata_size = 8};
    layout.first->image = (struct Image){.start = bytes + 24, .data = bytes + 24, .size = 32, .format = IMAGE_HUNK};

    assert(!prepareModules(&layout, &area));
    assert(!layout.table && !get32(area.module_array) && !get32(area.module_count));

    layout.first->next->image =
        (struct Image){.start = bytes + 56, .data = bytes + 56, .size = 8, .format = IMAGE_DATA};
    assert(prepareModules(&layout, &area));
    assert(!prepareModules(&layout, &area));
    assert(get32(area.kernel_module_list) == (uint32_t)(uintptr_t)layout.table);
    assert(get32(area.module_array) == get32(area.kernel_module_list));
    assert(get32(area.module_count) == 3);

    // Check the actual wire offsets, independently of the C member names.
    uint8_t expected[230 * 4] = {0};
    memcpy(expected, "Kickstart/kernel", 16);
    put32(expected + 192, base + 12);
    put32(expected + 196, 8);
    put32(expected + 202, 12);
    put32(expected + 206, 4);
    put32(expected + 210, base);
    put32(expected + 214, base + 20);
    memcpy(expected + 230, "board.card", 10);
    expected[230 + 201] = 1;
    put32(expected + 230 + 206, 32);
    put32(expected + 230 + 214, base + 24);
    memcpy(expected + 460, "settings", 8);
    expected[460 + 201] = 2;
    put32(expected + 460 + 206, 8);
    put32(expected + 460 + 214, base + 56);
    assert(!memcmp(layout.table, expected, sizeof(expected)));
    freeLayout(&layout);

    file = tmpfile();
    assert(file);
    fprintf(file, "LABEL Main\nEXEC %0192d", 0);
    rewind(file);
    assert(readLayout(file, "Main", &layout));
    fclose(file);
    layout.memory.data = (struct Region){.start = table, .capacity = sizeof(table)};
    layout.kernel->image = (struct Image){.start = bytes, .size = sizeof(bytes), .text_size = sizeof(bytes)};
    assert(!prepareModules(&layout, &area));
    assert(!layout.table);
    freeLayout(&layout);
}

static void checkMemory(void)
{
    struct BootMemory memory = {0};
    struct Image first = {.size = 108, .text_size = 64, .rodata_size = 32};
    struct Image second = {.size = 80, .text_size = 64};
    struct Image hunk = {.size = 128, .format = IMAGE_HUNK};

    assert(!planMemory(&memory, 3));
    assert(placeImage(&memory, &first, 32));
    assert(placeImage(&memory, &second, 64));
    assert(placeImage(&memory, &hunk, 32));
    assert(!first.start && !second.start && !hunk.start);
    assert(memory.text.used == 128 && memory.rodata.used == 32 && memory.data.used == 224);
    assert(!planMemory(&memory, SIZE_MAX));
    assert(planMemory(&memory, 3) && !planMemory(&memory, 3));

    uint8_t* block = calloc(1, memory.bytes + 2);
    assert(block);
    block[0] = block[memory.bytes + 1] = 0xa5;
    uint32_t required = memory.bytes - (memory.alignment - 1) + (-(uintptr_t)(block + 1) & (memory.alignment - 1));
    assert(!bindMemory(&memory, block + 1, required - 1));
    assert(bindMemory(&memory, block + 1, required));
    assert(!bindMemory(&memory, block + 1, memory.bytes));

    assert(placeImage(&memory, &first, 32));
    assert(placeImage(&memory, &second, 64));
    assert(placeImage(&memory, &hunk, 32));
    assert(!((uintptr_t)first.start & (memory.text.capacity - 1)));
    assert(second.start == first.start + 64);
    assert(first.rodata == first.start + memory.text.capacity);
    assert(first.data == first.rodata + memory.rodata.capacity);
    assert(second.data == first.data + 64 && hunk.start == first.data + 96);
    assert(!reserveTable(&memory, UINT32_MAX));
    assert((uint8_t*)reserveTable(&memory, 3) == first.data + 224);

    struct BootArea area = {0};
    memset(first.rodata, 0xa5, 8);
    struct Kernel kernel = {.boot_area = &area, .rodata_size = first.rodata + 2};
    assert(!setChipMemory(NULL, 0, 0x200000));
    assert(!setChipMemory(&area, 0x10008, 0x200000));
    assert(!setChipMemory(&area, 0, 0x10000));
    assert(!get32(area.chip_low) && !get32(area.chip_high));
    assert(setChipMemory(&area, 0x10000, 0x80000));
    assert(get32(area.chip_low) == 0x10000 && get32(area.chip_high) == 0x80000);
    assert(setChipMemory(&area, 0x400, 0x200000));
    assert(!setChipMemory(&area, 0x400000, 0x800000));
    assert(finishMemory(&memory, &kernel));
    assert(get32((uint8_t*)&area + 36) == 0x10000 && get32((uint8_t*)&area + 40) == 0x200000);
    assert(get32(area.text_low) == (uint32_t)(uintptr_t)first.start);
    assert(get32(area.text_size) == 512 * 1024);
    assert(get32(area.data_size) == 128 * 1024);
    assert(get32(first.rodata + 2) == 65536);
    assert(first.rodata[1] == 0xa5 && first.rodata[6] == 0xa5);
    assert(block[0] == 0xa5 && block[memory.bytes + 1] == 0xa5);
    free(block);

    memory = (struct BootMemory){0};
    memory.text.used = 8 * 1024 * 1024 + 1;
    assert(!planMemory(&memory, 1));
    memory.text.used = 8 * 1024 * 1024;
    memory.data.used = UINT32_MAX;
    assert(!planMemory(&memory, 1));
    memory.data.used = 0;
    memory.rodata.used = UINT32_MAX;
    assert(!planMemory(&memory, 1));
    memory.rodata.used = 0;
    assert(planMemory(&memory, 1));
}

static void checkHunk(void)
{
    // Code points to data and BSS. Data points back to the code.
    const uint32_t words[] = {1011, 0, 3, 0, 2, 3, 1, 2, 1001, 3, 0x12340000, 0x00025678, 4, 1004, 1, 1, 2, 0, 1015,
        0x00010002, 0x00080000, 1010, 1002, 1, 6, 1020, 0x00010000, 0, 1010, 1003, 2, 1008,
        2, 0x5f626173, 0x65000000, 0, 1, 0x656e6400, 8, 0, 1010};
    uint8_t bytes[sizeof(words)];
    for (size_t i = 0; i < sizeof(words) / 4; ++i) {
        put32(bytes + i * 4, words[i]);
    }

    struct Module module = {.bytes = bytes, .size = sizeof(bytes)};
    assert(loadHunk(&module));
    assert(!loadHunk(&module));

    uint8_t* start = module.image.start;
    uint32_t base = (uint32_t)(uintptr_t)start;
    assert(!(base & 31) && module.image.size == 96 && module.image.relocations == 3);
    assert(get32(start + 2) == base + 34 && get32(start + 8) == base + 68);
    assert(get32(start + 32) == base + 6);
    assert(start[0] == 0x12 && start[1] == 0x34 && start[6] == 0x56 && start[7] == 0x78);
    for (size_t i = 12; i < module.image.size; ++i) {
        if (i < 32 || i >= 36) {
            assert(!start[i]);
        }
    }

    free(module.image.allocation);
    module.image = (struct Image){0};
    for (module.size = 0; module.size < sizeof(bytes); ++module.size) {
        assert(!loadHunk(&module) && !module.image.allocation);
    }

    const struct {
        unsigned word;
        uint32_t value;
    } invalid[] = {{0, 0}, {1, 1}, {2, 0}, {3, 1}, {4, 3}, {5, UINT32_MAX}, {8, 999}, {9, 4}, {15, 3}, {16, 9},
        {19, 0x00010003}, {20, 0x00090000}, {31, 0}, {32, UINT32_MAX}, {36, 4}, {39, 1}, {40, 0}};

    for (size_t i = 0; i < sizeof(invalid) / sizeof(*invalid); ++i) {
        unsigned word = invalid[i].word;
        put32(bytes + word * 4, invalid[i].value);
        assert(!loadHunk(&module) && !module.image.allocation);
        put32(bytes + word * 4, words[word]);
    }
}

static void record(uint8_t* p, uint32_t location, unsigned symbol, unsigned type, int32_t addend)
{
    put32(p, location);
    put32(p + 4, (symbol << 8) | type);
    put32(p + 8, addend);
}

static void checkResidentElf(void)
{
    // A handler segment and a packed Resident in read-only storage. Their
    // pointers must survive placing code, constants and data in separate banks.
    uint8_t elf[508] = {
        127, 'E', 'L', 'F', 1, 2, 1, [17] = 2, [19] = 20, [23] = 1, [35] = 52, [41] = 52, [47] = 40, [49] = 6};
    uint8_t* symtab = elf + 52 + 4 * 40;
    uint8_t* rela = symtab + 40;
    uint8_t* segment = elf + 304;
    uint8_t* symbols = elf + 360;
    uint8_t* records = elf + 424;
    const uint32_t flags[] = {6, 2, 3};
    const uint32_t offsets[] = {292, 304, 356, 360};

    put32(elf + 24, 0x1004);
    for (unsigned i = 0; i < 3; ++i) {
        uint8_t* section = elf + 52 + (i + 1) * 40;
        uint8_t* symbol = symbols + (i + 1) * 16;
        uint32_t address = (i + 1) * 0x1000;

        put32(section + 4, 1);
        put32(section + 8, flags[i]);
        put32(section + 12, address);
        put32(section + 16, offsets[i]);
        put32(section + 20, offsets[i + 1] - offsets[i]);
        put32(section + 32, 4);

        put32(symbol + 4, address);
        symbol[12] = 3;
        symbol[15] = i + 1;
    }

    put32(symtab + 4, 2);
    put32(symtab + 16, symbols - elf);
    put32(symtab + 20, records - symbols);
    put32(symtab + 36, 16);
    put32(rela + 4, 4);
    put32(rela + 16, records - elf);
    put32(rela + 20, 7 * 12);
    put32(rela + 24, 4);
    put32(rela + 28, 2);
    put32(rela + 36, 12);

    put32(segment + 12, 0x4afc0000);
    memcpy(segment + 40, "test", 5);
    record(records, 0x2008, 1, 1, 4);
    record(records + 12, 0x200e, 2, 1, 12);
    record(records + 24, 0x2012, 2, 1, 52);
    record(records + 36, 0x201a, 2, 1, 40);
    record(records + 48, 0x201e, 2, 1, 40);
    record(records + 60, 0x2022, 1, 1, 8);
    record(records + 72, 0x2030, 3, 1, 0);

    struct BootMemory memory = {0};
    struct Module module = {.bytes = elf, .size = sizeof(elf), .memory = &memory};
    assert(loadElf(&module) && !module.image.start);
    assert(planMemory(&memory, 1));

    uint8_t* block = calloc(1, memory.bytes);
    assert(block && bindMemory(&memory, block, memory.bytes));
    assert(loadElf(&module) && module.image.relocations == 7);
    assert(module.image.entry == memory.text.start + 4);
    assert(module.image.rodata == memory.rodata.start && module.image.data == memory.data.start);

    segment = module.image.rodata;
    uint8_t* resident = segment + 12;
    assert(get32(segment + 8) == (uint32_t)(uintptr_t)module.image.entry);
    assert(resident[0] == 0x4a && resident[1] == 0xfc);
    assert(get32(resident + 2) == (uint32_t)(uintptr_t)resident);
    assert(get32(resident + 6) == (uint32_t)(uintptr_t)(segment + 52));
    assert(get32(resident + 14) == (uint32_t)(uintptr_t)(segment + 40));
    assert(get32(resident + 18) == get32(resident + 14));
    assert(get32(resident + 22) == (uint32_t)(uintptr_t)(memory.text.start + 8));
    assert(get32(segment + 48) == (uint32_t)(uintptr_t)memory.data.start);
    assert(!strcmp((char*)segment + 40, "test"));
    free(block);
}

static void checkElf(uint32_t address)
{
    // One code section, one zero-filled section, three symbols and seven RELA records.
    uint8_t elf[416] = {
        127, 'E', 'L', 'F', 1, 2, 1, [17] = 2, [19] = 20, [23] = 1, [35] = 52, [41] = 52, [47] = 40, [49] = 5};
    uint8_t* text = elf + 92;
    uint8_t* bss = text + 40;
    uint8_t* symtab = bss + 40;
    uint8_t* rela = symtab + 40;
    uint8_t* code = elf + 252;
    uint8_t* symbols = code + 32;
    uint8_t* records = symbols + 48;

    put32(elf + 24, address + 4);
    put32(text + 4, 1);
    put32(text + 8, 6);
    put32(text + 12, address);
    put32(text + 16, 252);
    put32(text + 20, 32);
    put32(text + 32, 4);
    put32(bss + 4, 8);
    put32(bss + 8, 3);
    put32(bss + 12, address * 2);
    put32(bss + 20, 16);
    put32(bss + 32, 32);
    put32(symtab + 4, 2);
    put32(symtab + 16, 284);
    put32(symtab + 20, 48);
    put32(symtab + 36, 16);
    put32(rela + 4, 4);
    put32(rela + 16, 332);
    put32(rela + 20, 84);
    put32(rela + 24, 3);
    put32(rela + 28, 1);
    put32(rela + 36, 12);

    put32(symbols + 20, address * 2 + 4);
    symbols[31] = 2;
    put32(symbols + 36, 0x12348001);
    symbols[46] = 0xff;
    symbols[47] = 0xf1;
    put32(code + 12, 0x4bfffffd);
    put32(code + 16, 0x41820001);
    record(records, address, 1, 1, -4);
    record(records + 12, address + 4, 2, 4, 0);
    record(records + 24, address + 6, 2, 5, 0);
    record(records + 36, address + 8, 2, 6, 0);
    record(records + 48, address + 12, 1, 10, 0);
    record(records + 60, address + 16, 1, 11, -32);
    record(records + 72, address + 20, 1, 26, 0);

    struct Module module = {.bytes = elf, .size = sizeof(elf)};

    assert(loadElf(&module));
    uint8_t* start = module.image.start;
    assert(!((uintptr_t)start & 31));
    assert(module.image.entry == start + 4);
    assert(module.image.size == 48 && module.image.relocations == 7);
    assert(module.image.text_size == 32 && !module.image.rodata_size);
    assert(get32(start) == (uint32_t)(uintptr_t)(start + 32));
    assert(get32(start + 4) == 0x80011234);
    assert(get32(start + 8) == 0x12350000);
    assert(get32(start + 12) == 0x48000019);
    assert(get32(start + 16) == 0x4182fff5);
    assert(get32(start + 20) == 16);
    assert(!memcmp(start + 32, (uint8_t[16]){0}, 16));
    assert(!loadElf(&module));
    free(module.image.allocation);
    module.image = (struct Image){0};

    // The production path relocates between nonadjacent code and writable
    // ranges, even when both ELF sections have the same link address.
    struct BootMemory memory = {0};
    module.memory = &memory;
    assert(loadElf(&module) && !module.image.start);
    assert(planMemory(&memory, 1));
    uint8_t* block = calloc(1, memory.bytes);
    assert(block && bindMemory(&memory, block, memory.bytes));
    // The test REL14 used a short displacement into the adjacent section.
    // It must fail once that section moves outside the branch's reach.
    struct BootMemory fresh = memory;
    assert(!loadElf(&module));
    memory = fresh;
    memset(block, 0, memory.bytes);
    record(records + 60, address + 16, 1, 11, -(int32_t)memory.text.capacity);
    assert(loadElf(&module));
    record(records + 60, address + 16, 1, 11, -32);
    start = module.image.start;
    assert(start == memory.text.start && module.image.data == memory.data.start);
    assert(module.image.entry == start + 4 && module.image.relocations == 7);
    assert(get32(start) == (uint32_t)(uintptr_t)memory.data.start);
    assert(get32(start + 16) == 0x4182fff5);
    assert(get32(start + 20) == memory.text.capacity - 16);
    assert(!memcmp(memory.data.start, (uint8_t[16]){0}, 16));
    assert(!module.image.allocation);
    free(block);
    module.memory = NULL;
    module.image = (struct Image){0};

    for (size_t size = 0; size < sizeof(elf); ++size) {
        module.size = size;
        assert(!loadElf(&module));
        assert(!module.image.allocation);
    }

    module.size = sizeof(elf);
    record(records, address + 30, 1, 1, 0);
    assert(!loadElf(&module));
    record(records, address, 3, 1, 0);
    assert(!loadElf(&module));
    record(records, address, 1, 255, 0);
    assert(!loadElf(&module));
    record(records, address, 1, 11, 32768);
    assert(!loadElf(&module));
    record(records, address, 1, 10, 1);
    assert(!loadElf(&module));
    record(records, address, 1, 1, 0);
    put32(rela + 24, 5);
    assert(!loadElf(&module));
    put32(rela + 24, 3);
    put32(bss + 32, 3);
    assert(!loadElf(&module));
}

static void checkKernel(void)
{
    // Both text and data start at zero in the Classic kernel's section headers.
    static const char names[] = "\0HAL_start\0HAL_BootArea\0reset_vector\0reset_vector_end\0"
                                "HAL_serial_putchar\0HAL_serial_getchar\0BA_SIZE\0HAL_RODataSize\0BA_CHIPHIGH";
    uint8_t elf[460 + sizeof(names)] = {
        127, 'E', 'L', 'F', 1, 2, 1, [17] = 2, [19] = 20, [23] = 1, [35] = 52, [41] = 52, [47] = 40, [49] = 6};
    uint8_t* text = elf + 92;
    uint8_t* rodata = text + 40;
    uint8_t* data = rodata + 40;
    uint8_t* symtab = data + 40;
    uint8_t* strtab = symtab + 40;
    uint8_t* symbols = elf + 316;

    put32(text + 4, 1);
    put32(text + 8, 6);
    put32(text + 16, 292);
    put32(text + 20, 12);
    put32(rodata + 4, 1);
    put32(rodata + 8, 2);
    put32(rodata + 16, 304);
    put32(rodata + 20, 8);
    put32(data + 4, 8);
    put32(data + 8, 3);
    put32(data + 16, 312);
    put32(data + 20, sizeof(struct BootArea));
    put32(symtab + 4, 2);
    put32(symtab + 16, 316);
    put32(symtab + 20, 144);
    put32(symtab + 24, 5);
    put32(symtab + 36, 16);
    put32(strtab + 4, 3);
    put32(strtab + 16, 460);
    put32(strtab + 20, sizeof(names));
    memcpy(elf + 460, names, sizeof(names));

    unsigned name = 1;
    for (unsigned i = 1; i <= 8; ++i) {
        uint8_t* symbol = symbols + 16 * i;

        put32(symbol, name);
        symbol[12] = 0x10;
        symbol[15] = i == 2 ? 3 : 1;
        name += strlen(names + name) + 1;
    }

    put32(symbols + 52, 4);
    put32(symbols + 68, 12);
    put32(symbols + 84, 4);
    put32(symbols + 100, 8);
    put32(symbols + 116, 340);
    symbols[124] = 0;
    symbols[126] = 0xff;
    symbols[127] = 0xf1;

    // Classic 53.89 puts HAL_RODataSize two bytes past a word boundary.
    uint8_t* ro_size = symbols + 128;
    put32(ro_size + 4, 2);
    ro_size[15] = 2;

    struct Module module = {.bytes = elf, .size = sizeof(elf)};
    struct Kernel kernel = {0};

    assert(loadKernel(&module, &kernel));
    assert(kernel.rodata_size == module.image.rodata + 2);
    assert((uint8_t*)kernel.boot_area == module.image.start + 20);
    assert(kernel.reset_vector == module.image.start + 4 && kernel.reset_size == 8);

    uint8_t* area = (uint8_t*)kernel.boot_area;
    uint32_t base = (uint32_t)(uintptr_t)module.image.start;
    char command[257];

    memset(command, 'x', sizeof(command) - 1);
    command[256] = 0;
    memset(area, 0x5a, sizeof(struct BootArea));
    assert(!prepareBootArea(&kernel, 0, "test"));
    assert(!prepareBootArea(&kernel, 709379, command));
    for (unsigned i = 0; i < sizeof(struct BootArea); ++i) {
        assert(area[i] == 0x5a);
    }

    command[255] = 0;
    assert(prepareBootArea(&kernel, 709379, command));
    assert(get32(area) == base);
    assert(get32(area + 4) == base + 4);
    assert(get32(area + 8) == base + 8);
    assert(get32(area + 12) == 0x5a5a5a5a);
    assert(get32(area + 16) == 709379);
    assert(!memcmp(area + 72, command, 256));
    assert(get32(area + 328) == 0x5a5a5a5a);
    assert(prepareBootArea(&kernel, 709379, ""));
    assert(area[72] == 0);

    free(module.image.allocation);
    module.image = (struct Image){0};

    put32(ro_size + 4, 6);
    assert(!loadKernel(&module, &kernel));
    put32(ro_size + 4, 4);
    ro_size[15] = 1;
    assert(!loadKernel(&module, &kernel));
    ro_size[15] = 3;
    assert(!loadKernel(&module, &kernel));
    ro_size[15] = 2;
    put32(symbols + 84, 2);
    assert(!loadKernel(&module, &kernel));
    put32(symbols + 84, 4);

    // Kernels without HAL_RODataSize remain supported.
    put32(symtab + 20, 128);
    put32(symbols + 116, 344);
    assert(!loadKernel(&module, &kernel));
    uint32_t size_name = get32(symbols + 112);
    put32(symbols + 112, name);
    put32(symbols + 116, 36);
    assert(!loadKernel(&module, &kernel));
    put32(symbols + 116, 40);
    assert(loadKernel(&module, &kernel));
    assert(!kernel.rodata_size);
    free(module.image.allocation);
    module.image = (struct Image){0};
    put32(symbols + 112, size_name);
    put32(symbols + 116, 340);
    put32(data + 20, 339);
    assert(!loadKernel(&module, &kernel));
    put32(data + 20, 340);
    symbols[95] = 2;
    assert(!loadKernel(&module, &kernel));
    symbols[95] = 1;
    put32(symbols + 68, 4);
    assert(!loadKernel(&module, &kernel));
    put32(symbols + 68, 12);
    put32(symbols + 20, 4);
    assert(!loadKernel(&module, &kernel));
    put32(symbols + 20, 0);
    put32(data + 8, 2);
    assert(!loadKernel(&module, &kernel));
    put32(data + 8, 3);
    put32(strtab + 20, size_name + strlen(names + size_name));
    assert(!loadKernel(&module, &kernel));
    put32(strtab + 20, sizeof(names));
    put32(symbols + 32, sizeof(names));
    assert(!loadKernel(&module, &kernel));
    put32(symtab + 24, 6);
    assert(!loadKernel(&module, &kernel));
    assert(!module.image.allocation);
}

static void checkFastBank(void)
{
    enum { MIB = 1024 * 1024 };
    struct BootMemory memory = {0};
    struct FastBank bank;

    assert(!planFastBank(&memory, 128 * MIB, 256 * MIB, &bank));
    memory.text.used = 5 * MIB;
    memory.data.used = 2 * MIB - 1024;
    assert(planMemory(&memory, 1));
    assert(!planFastBank(&memory, 0, 128 * MIB, &bank));
    assert(!planFastBank(&memory, 256 * MIB, 512 * MIB, &bank));
    assert(!planFastBank(&memory, 0xf0000000U, UINT32_MAX, &bank));
    assert(!planFastBank(&memory, 240 * MIB, 520 * MIB, &bank));
    assert(!planFastBank(&memory, 128 * MIB, 160 * MIB, &bank));
    assert(planFastBank(&memory, 128 * MIB + 8, 201 * MIB + 1, &bank));
    assert(bank.lower == 136 * MIB && bank.text == 144 * MIB && bank.upper == 201 * MIB);
    assert(bank.kernel_size == 14 * MIB && bank.page_size == 33 * MIB);
    assert(planFastBank(&memory, 240 * MIB, 700 * MIB, &bank));
    assert(bank.lower == 512 * MIB && bank.text == 520 * MIB && bank.upper == 700 * MIB);
    assert(bank.kernel_size == 30 * MIB && bank.page_size == 140 * MIB);

    // Keep an identical early mapping when only the physical page pool grows.
    assert(planFastBank(&memory, 144 * MIB, 256 * MIB, &bank));
    assert(bank.page_size == 64 * MIB);
    assert(planFastBank(&memory, 144 * MIB, 1024 * MIB + 123, &bank));
    assert(bank.text == 152 * MIB && bank.upper == 1024 * MIB);
    assert(bank.kernel_size == 30 * MIB && bank.page_size == 832 * MIB);
    assert(planFastBank(&memory, 144 * MIB, UINT32_MAX, &bank));
    assert(bank.upper == 0xf0000000U && bank.page_size == bank.upper - 192 * MIB);

    uint8_t version[] = "ELF\0$VER: kernel 53.70 (16.10.2014) Classic PowerPC";
    struct Module module = {.bytes = version, .size = sizeof(version)};
    memory.classic_boot_bank = classicBootBankRequired(&module);
    assert(memory.classic_boot_bank);
    module.size = sizeof("ELF\0$VER: kernel 53.7") - 1;
    assert(!classicBootBankRequired(&module));
    module.size = sizeof(version);
    version[sizeof("ELF\0$VER: kernel 53.7") - 1] = '1';
    assert(!classicBootBankRequired(&module));

    // The Update 1 kernel can be supplied separately from the CD.
    uint8_t update[] = "$other\0$VER: kernel 53.89 (28.11.2016) Classic PowerPC";
    module.bytes = update;
    module.size = sizeof("$other\0$VER: kernel 53.89") - 1;
    assert(!classicBootBankRequired(&module));
    module.size = sizeof(update);
    memory.classic_boot_bank = classicBootBankRequired(&module);
    assert(memory.classic_boot_bank);
    assert(planFastBank(&memory, 144 * MIB, 1023 * MIB, &bank));
    assert(bank.lower == 192 * MIB && bank.text == 200 * MIB && bank.upper == 256 * MIB);

    assert(planFastBank(&memory, 128 * MIB, 1024 * MIB, &bank));
    assert(bank.lower == 128 * MIB && bank.upper == 256 * MIB);
    assert(planFastBank(&memory, 144 * MIB, 1024 * MIB, &bank));
    assert(bank.lower == 192 * MIB && bank.text == 200 * MIB && bank.upper == 256 * MIB);
    assert(bank.page_size == 32 * MIB);
    assert(!planFastBank(&memory, 224 * MIB, 1024 * MIB, &bank));
    assert(planFastBank(&memory, 1040 * MIB, 1280 * MIB, &bank));
    assert(bank.lower == 1152 * MIB && bank.upper == 1280 * MIB);

    for (uint32_t lower = 128 * MIB; lower <= 192 * MIB; lower += MIB) {
        assert(planFastBank(&memory, lower, 1024 * MIB, &bank));
        assert(bank.lower >= lower && bank.upper <= 256 * MIB);
        for (uint32_t block = 4096; block < bank.upper - bank.lower; block *= 2) {
            assert((bank.lower ^ block) == bank.lower + block);
        }
    }

    memory = (struct BootMemory){0};
    memory.text.used = 5 * MIB;
    memory.data.used = 9 * MIB - 1024;
    assert(planMemory(&memory, 1));
    assert(planFastBank(&memory, 128 * MIB, 192 * MIB, &bank));
    assert(bank.kernel_size == 23 * MIB && bank.page_size == 16 * MIB);

    // The hash table still needs all seven low HTABORG bits clear when
    // the executable BAT is smaller than the table.
    for (uint32_t text = MIB / 2; text <= 8 * MIB; text *= 2) {
        memory = (struct BootMemory){0};
        memory.text.used = text - 1;
        assert(planMemory(&memory, 1));
        assert(memory.text.capacity == text);

        assert(planFastBank(&memory, 128 * MIB + 8, 201 * MIB, &bank));
        assert(bank.lower == 136 * MIB && bank.text == 144 * MIB);
        assert(bank.text + text + memory.data.capacity + bank.kernel_size + bank.page_size == bank.upper);
        assert(!planFastBank(&memory, 128 * MIB + 8, 160 * MIB + text, &bank));
    }
}

int main(void)
{
    checkExample("examples/KickLayout-PC", "UT0:virtiogfx.card");
    checkExample("examples/KickLayout-CD", "UT0:VirtioMonitor.kmod");
    checkLayout("LABEL Other\nEXEC ignored\n\nLABEL Main\r\nEXEC My Kernel\r\n; comment\n"
                "MODULE one ; inline\nMODULE\ttwo\n\nLABEL Last\nEXEC ignored",
        "main", true);
    checkLayout("LABEL Main\nEXEC x\nEXEC y", "Main", false);
    checkLayout("LABEL Main\nMODULE y", "Main", false);
    checkLayout("LABEL Main\nEXEC x\nMODULE", "Main", false);
    checkLayout("LABEL Main\nEXEC x\n\nLABEL Main\nEXEC y", "Main", false);
    checkLayout("LABEL Other\nEXEC x", "Main", false);
    checkElf(0);
    checkElf(0x1000000);
    checkResidentElf();
    checkKernel();
    checkHunk();
    checkModules();
    checkDataModule();
    checkMemory();
    checkFastBank();
    return 0;
}
