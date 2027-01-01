// SPDX-License-Identifier: MPL-2.0
#include "bytes.h"
#include "loader.h"
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

enum {
    ET_REL = 1,
    ET_EXEC = 2,
    EM_PPC = 20,
    SHN_ABS = 0xfff1,
    SHT_PROGBITS = 1,
    SHT_SYMTAB = 2,
    SHT_STRTAB = 3,
    SHT_RELA = 4,
    SHT_NOBITS = 8,
    SHT_REL = 9,
    SHF_WRITE = 1,
    SHF_ALLOC = 2,
    SHF_EXECINSTR = 4,
    STB_GLOBAL = 1,
    SECTION_SIZE = 40,
    SYMBOL_SIZE = 16,
    RELA_SIZE = 12
};

enum {
    R_PPC_ADDR32 = 1,
    R_PPC_ADDR16_LO = 4,
    R_PPC_ADDR16_HI = 5,
    R_PPC_ADDR16_HA = 6,
    R_PPC_REL24 = 10,
    R_PPC_REL14 = 11,
    R_PPC_REL32 = 26
};

struct Section {
    const uint8_t* header;
    uint32_t address;
    uint32_t offset;
    uint32_t size;
    uint32_t flags;
    uint32_t type;
    uint32_t position;
    uint8_t* destination;
};

// Classic kernels can give every section a link address of zero, including
// executable ELF files. Place each allocated section using its own alignment.
static bool placeSections(const struct Module* module, struct Section* sections, uint32_t count, struct Image* image)
{
    uint32_t alignment = 4;
    uint32_t size = 0;
    uint32_t entry = read32(module->bytes + 24);
    uint32_t entry_offset = UINT32_MAX;
    const uint8_t* table = module->bytes + read32(module->bytes + 32);
    enum { TEXT, RODATA, DATA } previous = TEXT;

    // Splitting the three groups must preserve every section's alignment.
    if (module->memory) {
        alignment = 32;
        for (uint32_t i = 1; i < count; ++i) {
            const uint8_t* header = table + i * SECTION_SIZE;
            if ((read32(header + 8) & SHF_ALLOC) && read32(header + 32) > alignment) {
                alignment = read32(header + 32);
            }
        }
    }

    for (uint32_t i = 1; i < count; ++i) {
        struct Section* section = &sections[i];
        const uint8_t* header = table + i * SECTION_SIZE;

        section->header = header;
        section->type = read32(header + 4);
        section->flags = read32(header + 8);
        section->address = read32(header + 12);
        section->offset = read32(header + 16);
        section->size = read32(header + 20);

        if (section->type != SHT_NOBITS &&
            (section->offset > module->size || section->size > module->size - section->offset)) {
            return false;
        }

        if (!(section->flags & SHF_ALLOC)) {
            continue;
        }

        uint32_t align = read32(header + 32);
        if (!align) {
            align = 1;
        }

        if ((section->type != SHT_PROGBITS && section->type != SHT_NOBITS) || (align & (align - 1)) ||
            section->size > UINT32_MAX - section->address) {
            return false;
        }

        unsigned kind = (section->flags & SHF_EXECINSTR) ? TEXT : (section->flags & SHF_WRITE) ? DATA : RODATA;
        if (module->memory && kind != previous) {
            align = alignment;
        }

        if (align > alignment) {
            alignment = align;
        }

        if (size > UINT32_MAX - (align - 1)) {
            return false;
        }

        section->position = (size + align - 1) & ~(align - 1);
        if (section->size > UINT32_MAX - section->position) {
            return false;
        }
        size = section->position + section->size;

        // Classic describes only one range of each kind per image. Keep
        // alignment gaps within the preceding range, never across modules.
        if (section->size) {
            if (kind < previous) {
                return false;
            }

            if (kind != previous) {
                if (previous == TEXT) {
                    image->text_size = section->position;
                } else {
                    image->rodata_size = section->position - image->text_size;
                }
                previous = kind;
            }
        }

        if ((section->flags & SHF_EXECINSTR) && entry >= section->address && entry - section->address < section->size) {
            uint32_t offset = entry - section->address;
            if (section->type != SHT_PROGBITS || entry_offset != UINT32_MAX || section->size - offset < 4) {
                return false;
            }
            entry_offset = section->position + offset;
        }
    }

    if ((entry_offset & 3) || size > UINT32_MAX - (alignment - 1)) {
        return false;
    }

    image->size = size;
    if (previous == TEXT) {
        image->text_size = size;
    } else if (previous == RODATA) {
        image->rodata_size = size - image->text_size;
    }

    if (!placeImage(module->memory, image, alignment)) {
        return false;
    }

    if (!image->start) {
        return true;
    }

    image->entry = image->start + entry_offset;
    uint32_t data_offset = image->text_size + image->rodata_size;
    for (uint32_t i = 1; i < count; ++i) {
        struct Section* section = &sections[i];
        if (!(section->flags & SHF_ALLOC)) {
            continue;
        }

        uint32_t pos = section->position;
        if (pos < image->text_size) {
            section->destination = image->start + pos;
        } else if (pos < data_offset) {
            section->destination = image->rodata + (pos - image->text_size);
        } else if (image->data) {
            section->destination = image->data + (pos - data_offset);
        } else if (image->rodata_size) {
            section->destination = image->rodata + image->rodata_size;
        } else {
            section->destination = image->start + image->text_size;
        }

        if (section->type == SHT_PROGBITS && section->size) {
            memcpy(section->destination, module->bytes + section->offset, section->size);
        }
    }

    return true;
}

static bool applyRelocation(uint8_t* location, uint32_t type, uint32_t value)
{
    uint32_t relative = value - (uint32_t)(uintptr_t)location;

    switch (type) {
        case R_PPC_ADDR32:
            write32(location, value);
            break;
        case R_PPC_ADDR16_LO:
            write16(location, value);
            break;
        case R_PPC_ADDR16_HI:
            write16(location, value >> 16);
            break;
        case R_PPC_ADDR16_HA:
            write16(location, (value + 0x8000) >> 16);
            break;
        case R_PPC_REL32:
            write32(location, relative);
            break;
        case R_PPC_REL24:
        case R_PPC_REL14: {
            uint32_t limit = type == R_PPC_REL24 ? 0x02000000 : 0x8000;
            uint32_t mask = 2 * limit - 4;

            // Signed word displacement. Preserve the opcode, condition and link bits.
            if (((uintptr_t)location & 3) || (relative & 3) || relative + limit >= 2 * limit) {
                return false;
            }

            write32(location, (read32(location) & ~mask) | (relative & mask));
            break;
        }
        default:
            return false;
    }

    return true;
}

static bool relocate(const struct Module* module, const struct Section* sections, uint32_t count, struct Image* image)
{
    const uint8_t* elf = module->bytes;

    for (uint32_t i = 1; i < count; ++i) {
        const struct Section* rel = &sections[i];

        if (rel->type != SHT_RELA && rel->type != SHT_REL) {
            continue;
        }

        uint32_t target = read32(rel->header + 28);
        uint32_t link = read32(rel->header + 24);

        if (!target || target >= count || link >= count) {
            return false;
        }

        const struct Section* dest = &sections[target];
        if (!(dest->flags & SHF_ALLOC)) {
            continue;
        }

        const struct Section* symbols = &sections[link];
        if (rel->type != SHT_RELA || read32(rel->header + 36) != RELA_SIZE || rel->size % RELA_SIZE ||
            symbols->type != SHT_SYMTAB || read32(symbols->header + 36) != SYMBOL_SIZE || symbols->size % SYMBOL_SIZE) {
            return false;
        }

        for (uint32_t j = 0; j < rel->size; j += RELA_SIZE) {
            const uint8_t* record = elf + rel->offset + j;
            uint32_t info = read32(record + 4);
            uint32_t type = info & 255;
            uint32_t index = info >> 8;
            uint32_t pos = read32(record);
            uint32_t width = type >= R_PPC_ADDR16_LO && type <= R_PPC_ADDR16_HA ? 2 : 4;

            if (index >= symbols->size / SYMBOL_SIZE || pos < dest->address || width > dest->size ||
                pos - dest->address > dest->size - width) {
                return false;
            }

            const uint8_t* symbol = elf + symbols->offset + index * SYMBOL_SIZE;
            uint32_t section_index = read16(symbol + 14);
            uint32_t value = read32(symbol + 4);

            if (section_index != SHN_ABS) {
                if (section_index >= count) {
                    return false;
                }

                const struct Section* source = &sections[section_index];
                if (!(source->flags & SHF_ALLOC) || value < source->address || value - source->address > source->size) {
                    return false;
                }

                value = (uint32_t)(uintptr_t)(source->destination) + (value - source->address);
            }

            uint8_t* location = dest->destination + (pos - dest->address);
            if (!applyRelocation(location, type, value + read32(record + 8))) {
                return false;
            }
            ++image->relocations;
        }
    }

    return true;
}

// Some kernels retain multiple local copies of the assembly layout constants.
// Reject a conflicting definition before accepting the writable boot area.
static bool checkBootField(const char* name, uint32_t value)
{
    static const struct {
        const char* name;
        size_t offset;
    } fields[] = {{"BA_INITIAL_PC", offsetof(struct BootArea, initial_pc)},
        {"BA_CONSOLE_PUT", offsetof(struct BootArea, console_put)},
        {"BA_CONSOLE_GET", offsetof(struct BootArea, console_get)},
        {"BA_INITIAL_STACK", offsetof(struct BootArea, initial_stack)},
        {"BA_ECLOCKFREQUENCY", offsetof(struct BootArea, eclock_frequency)},
        {"BA_TIMEBASELOWER", offsetof(struct BootArea, timebase_lower)},
        {"BA_TIMEBASEUPPER", offsetof(struct BootArea, timebase_upper)},
        {"BA_FLUSHBUFFER", offsetof(struct BootArea, flush_buffer)},
        {"BA_FLUSHBUFFERSIZE", offsetof(struct BootArea, flush_buffer_size)},
        {"BA_CHIPLOW", offsetof(struct BootArea, chip_low)}, {"BA_CHIPHIGH", offsetof(struct BootArea, chip_high)},
        {"BA_MAINLOW", offsetof(struct BootArea, main_low)}, {"BA_MAINHIGH", offsetof(struct BootArea, main_high)},
        {"BA_TEXTLOW", offsetof(struct BootArea, text_low)}, {"BA_TEXTSIZE", offsetof(struct BootArea, text_size)},
        {"BA_DATASIZE", offsetof(struct BootArea, data_size)},
        {"BA_KERNMEMSIZE", offsetof(struct BootArea, kernel_memory_size)},
        {"BA_PAGESIZE", offsetof(struct BootArea, page_size)}, {"BA_CMDLINE", offsetof(struct BootArea, command_line)},
        {"BA_KERNELMODULELIST", offsetof(struct BootArea, kernel_module_list)},
        {"BA_MODULEARRAY", offsetof(struct BootArea, module_array)},
        {"BA_MODULENUM", offsetof(struct BootArea, module_count)}, {"BA_SIZE", sizeof(struct BootArea)}};

    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); ++i) {
        if (!strcmp(name, fields[i].name)) {
            return value == fields[i].offset;
        }
    }

    return true;
}

// The Classic reset vector obtains the entry address from the boot area.
// Both are defined by the kernel, independently of its placement in RAM.
static bool kernelSymbols(const uint8_t* elf, const struct Section* sections, uint32_t count, const struct Image* image,
    struct Kernel* kernel)
{
    enum { START, BOOT, RESET, END, PUT, GET, RO_SIZE, REQUIRED };
    static const char* const names[] = {"HAL_start", "HAL_BootArea", "reset_vector", "reset_vector_end",
        "HAL_serial_putchar", "HAL_serial_getchar", "HAL_RODataSize"};
    uint8_t* address[REQUIRED] = {0};
    uint32_t section[REQUIRED] = {0};

    for (uint32_t i = 1; i < count; ++i) {
        const struct Section* table = &sections[i];
        if (table->type != SHT_SYMTAB) {
            continue;
        }

        uint32_t link = read32(table->header + 24);
        if (link >= count || sections[link].type != SHT_STRTAB || read32(table->header + 36) != SYMBOL_SIZE ||
            table->size % SYMBOL_SIZE) {
            return false;
        }

        const struct Section* strings = &sections[link];
        for (uint32_t j = 0; j < table->size; j += SYMBOL_SIZE) {
            const uint8_t* symbol = elf + table->offset + j;
            uint32_t index = read16(symbol + 14);
            if (index != SHN_ABS && (symbol[12] >> 4) != STB_GLOBAL) {
                continue;
            }

            uint32_t name = read32(symbol);
            if (name >= strings->size) {
                return false;
            }

            const char* text = (const char*)elf + strings->offset + name;
            if (!memchr(text, 0, strings->size - name)) {
                return false;
            }

            uint32_t value = read32(symbol + 4);
            if (index == SHN_ABS) {
                if (!strncmp(text, "BA_", 3) && !checkBootField(text, value)) {
                    return false;
                }
                continue;
            }

            for (unsigned k = 0; k < REQUIRED; ++k) {
                if (strcmp(text, names[k])) {
                    continue;
                }

                if (address[k] || !index || index >= count) {
                    return false;
                }

                const struct Section* source = &sections[index];
                uint32_t flags = SHF_ALLOC;
                if (k == BOOT) {
                    flags |= SHF_WRITE;
                } else if (k == RO_SIZE) {
                    if (source->flags & (SHF_EXECINSTR | SHF_WRITE)) {
                        return false;
                    }
                } else {
                    flags |= SHF_EXECINSTR;
                }
                uint32_t width = k == BOOT ? sizeof(struct BootArea) : (k == END ? 0 : 4);

                if ((source->flags & flags) != flags || (k != BOOT && source->type != SHT_PROGBITS) ||
                    value < source->address || source->size < width || value - source->address > source->size - width) {
                    return false;
                }

                section[k] = index;
                address[k] = source->destination + (value - source->address);

                // HAL_RODataSize is written bytewise and can be unaligned (Classic 53.89).
                if (k != RO_SIZE && ((uintptr_t)address[k] & 3)) {
                    return false;
                }
                break;
            }
        }
    }

    if (address[START] != image->entry || !address[BOOT] || !address[RESET] || !address[END] || !address[PUT] ||
        !address[GET] || section[RESET] != section[END] || address[END] <= address[RESET]) {
        return false;
    }

    kernel->boot_area = (struct BootArea*)address[BOOT];
    kernel->reset_vector = address[RESET];
    kernel->reset_size = address[END] - address[RESET];
    kernel->entry = address[START];
    kernel->console_put = address[PUT];
    kernel->console_get = address[GET];
    kernel->rodata_size = address[RO_SIZE];
    return true;
}

bool prepareBootArea(const struct Kernel* kernel, uint32_t eclock_frequency, const char* command_line)
{
    struct BootArea* area = kernel->boot_area;
    size_t length = strlen(command_line);

    if (!area || !kernel->entry || !kernel->console_put || !kernel->console_get || !eclock_frequency ||
        length >= sizeof(area->command_line)) {
        return false;
    }

    write32(area->initial_pc, (uint32_t)(uintptr_t)kernel->entry);
    write32(area->console_put, (uint32_t)(uintptr_t)kernel->console_put);
    write32(area->console_get, (uint32_t)(uintptr_t)kernel->console_get);
    write32(area->eclock_frequency, eclock_frequency);
    memcpy(area->command_line, command_line, length + 1);
    return true;
}

static bool loadImage(struct Module* module, struct Kernel* kernel)
{
    const uint8_t* elf = module->bytes;

    if (module->image.start || !elf || module->size < 52 || memcmp(elf, "\177ELF\1\2\1", 7) ||
        (read16(elf + 16) != ET_EXEC && read16(elf + 16) != ET_REL) || read16(elf + 18) != EM_PPC ||
        read32(elf + 20) != 1 || read16(elf + 40) != 52 || read16(elf + 46) != SECTION_SIZE) {
        return false;
    }

    uint32_t offset = read32(elf + 32);
    uint32_t count = read16(elf + 48);
    if (count < 2 || offset > module->size || count > (module->size - offset) / SECTION_SIZE) {
        return false;
    }

    struct Section* sections = calloc(count, sizeof(*sections));
    if (!sections) {
        return false;
    }

    struct Image image = {0};
    bool valid = placeSections(module, sections, count, &image);
    if (valid && image.start) {
        valid = relocate(module, sections, count, &image);
    }
    if (valid && image.start && kernel) {
        valid = kernelSymbols(elf, sections, count, &image, kernel);
    }
    free(sections);

    if (!valid) {
        free(image.allocation);
        return false;
    }

    module->image = image;
    return true;
}

bool loadElf(struct Module* module)
{
    return loadImage(module, NULL);
}

bool loadKernel(struct Module* module, struct Kernel* kernel)
{
    return loadImage(module, kernel);
}
