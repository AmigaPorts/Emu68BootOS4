// SPDX-License-Identifier: MPL-2.0
#include "bytes.h"
#include "loader.h"
#include <stdlib.h>
#include <string.h>

// Classic starts with one instruction BAT covering all executable sections.
// The read-only and writable areas are sized in 64 KiB units.
enum { LINE = 32, GRANULE = 65536, MIN_TEXT = 512 * 1024, MAX_TEXT = 8 * 1024 * 1024 };

static bool roundUp(uint32_t value, uint32_t alignment, uint32_t* result)
{
    uint32_t mask = alignment - 1;
    if (value > UINT32_MAX - mask) {
        return false;
    }

    *result = (value + mask) & ~mask;
    return true;
}

// The same walk measures each region before allocation and fills it afterward.
static bool reserve(struct Region* region, uint32_t length, uint32_t alignment, uint8_t** address)
{
    if (!length) {
        *address = NULL;
        return true;
    }

    uint32_t offset;
    if (!roundUp(region->used, alignment, &offset) || length > UINT32_MAX - offset) {
        return false;
    }

    if (region->start) {
        if (offset + length > region->capacity) {
            return false;
        }
        *address = region->start + offset;
    }

    region->used = offset + length;
    return true;
}

bool placeImage(struct BootMemory* memory, struct Image* image, uint32_t alignment)
{
    if (!alignment || (alignment & (alignment - 1)) || !image->size || image->text_size > image->size ||
        image->rodata_size > image->size - image->text_size) {
        return false;
    }

    uint32_t data_offset = image->text_size + image->rodata_size;
    if (!memory) {
        // A single, independently loaded module owns its allocation.
        if (image->size > UINT32_MAX - (alignment - 1)) {
            return false;
        }
        image->allocation = calloc(1, image->size + alignment - 1);
        if (!image->allocation) {
            return false;
        }

        uintptr_t padding = -(uintptr_t)image->allocation & (alignment - 1);
        image->start = (uint8_t*)image->allocation + padding;
        image->rodata = image->start + image->text_size;
        image->data = image->start + data_offset;
        return true;
    }

    if (alignment > GRANULE) {
        return false;
    }
    if (alignment < LINE) {
        alignment = LINE;
    }

    if (!reserve(&memory->text, image->text_size, alignment, &image->start) ||
        !reserve(&memory->rodata, image->rodata_size, alignment, &image->rodata) ||
        !reserve(&memory->data, image->size - data_offset, alignment, &image->data)) {
        return false;
    }

    if (!image->text_size) {
        image->start = image->data;
    }
    return true;
}

bool planMemory(struct BootMemory* memory, size_t entries)
{
    if (!entries || entries >= UINT32_MAX / sizeof(struct BootModule) || !memory->text.used ||
        memory->text.used > MAX_TEXT || memory->bytes) {
        return false;
    }

    uint32_t text = MIN_TEXT;
    while (text <= memory->text.used && text < MAX_TEXT) {
        text *= 2;
    }

    uint32_t rodata;
    uint32_t data;
    uint32_t table = (entries + 1) * sizeof(struct BootModule);
    if (!roundUp(memory->rodata.used, GRANULE, &rodata) || !roundUp(memory->data.used, LINE, &data) ||
        table > UINT32_MAX - data || !roundUp(data + table, GRANULE, &data) || rodata > UINT32_MAX - text ||
        data > UINT32_MAX - text - rodata || text + rodata + data > UINT32_MAX - (text - 1)) {
        return false;
    }

    memory->alignment = text;
    memory->text.capacity = text;
    memory->rodata.capacity = rodata;
    memory->data.capacity = data;
    memory->bytes = text + rodata + data + text - 1;
    return true;
}

// Both the Classic CD and Update 1 need an aligned Fast RAM bank.
// Match the kernel itself, since an external layout can replace the CD kernel.
bool classicBootBankRequired(const struct Module* kernel)
{
    static const char cd[] = "VER: kernel 53.70 ";
    static const char update1[] = "VER: kernel 53.89 ";

    _Static_assert(sizeof(cd) == sizeof(update1), "Classic kernel version lengths");

    const size_t length = sizeof(cd) - 1;
    const uint8_t* bytes = kernel->bytes;
    size_t left = kernel->size;

    while (left > length) {
        const uint8_t* tag = memchr(bytes, '$', left - length);
        if (!tag) {
            break;
        }

        if (!memcmp(tag + 1, cd, length) || !memcmp(tag + 1, update1, length)) {
            return true;
        }

        left -= (size_t)(tag - bytes) + 1;
        bytes = tag + 1;
    }

    return false;
}

// HAL_reset maps low memory and I/O separately. The early kernel, including
// the MMU workspace preceding its instructions, must fit in one data BAT.
bool planFastBank(const struct BootMemory* memory, uint32_t lower, uint32_t upper, struct FastBank* bank)
{
    enum { MIB = 1024 * 1024, BAT = 128 * MIB, HASH_TABLE = 8 * MIB, IO_BASE = 0xf0000000U };

    if (!memory->bytes || !bank || lower >= upper) {
        return false;
    }

    uint32_t text = memory->text.capacity;
    uint32_t data = memory->rodata.capacity + memory->data.capacity;
    if (data >= BAT) {
        return false;
    }

    // With 53.70, ENV reached a null call with the kernel at $20800000.
    // Keep the executable BAT in segment zero when available.
    // Its buddy bitmap is bank-relative but the buddy lookup uses absolute
    // addresses. Use the largest naturally aligned interval in this BAT.
    if (memory->classic_boot_bank) {
        uint32_t limit = upper < IO_BASE ? upper : IO_BASE;
        uint32_t start = lower > BAT ? lower : BAT;
        uint32_t largest = 0;
        if (start < 2 * BAT) {
            if (limit > 2 * BAT) {
                limit = 2 * BAT;
            }
        } else if (start < 4 * BAT) {
            start = 4 * BAT;
        }

        for (uint32_t alignment = 1U << 31; alignment >= HASH_TABLE; alignment >>= 1) {
            uint32_t candidate;
            if (roundUp(start, alignment, &candidate) && candidate < limit) {
                uint32_t size = limit - candidate;
                if (size > alignment) {
                    size = alignment;
                }
                if (size > largest) {
                    largest = size;
                    lower = candidate;
                }
            }
        }

        if (!largest) {
            return false;
        }
        upper = lower + largest;
    }

    // The Classic HAL reserves 256..512 MiB for executable mappings.
    // Intersect each remaining BAT with this actual Exec free chunk.
    uint32_t end = (upper < IO_BASE ? upper : IO_BASE) & ~(GRANULE - 1U);
    for (uint32_t base = BAT; base < end; base += BAT) {
        if (base + BAT <= lower || (base >= 256 * MIB && base < 512 * MIB)) {
            continue;
        }

        // HAL_SetupMMU places the hash table directly before the text.
        // SDR1 requires alignment to the table size even for a small BAT.
        uint32_t start;
        if (!roundUp(lower > base ? lower : base, HASH_TABLE, &start)) {
            return false;
        }

        // Only the startup allocation must fit the initial BAT. The Classic
        // page allocator takes physical pages from the rest of the same chunk.
        uint32_t early_end = end < base + BAT ? end : base + BAT;
        if (start >= early_end || early_end - start <= HASH_TABLE + text) {
            continue;
        }

        // Classic uses a 16 or 32 MiB data and kernel pool. For large
        // module sets it rounds twice the data requirement up to a power of two.
        uint32_t pool = end - start >= 90 * MIB ? 32 * MIB : 16 * MIB;
        if (data > pool / 7) {
            pool = MIB;
            while (pool < 2 * data) {
                pool *= 2;
            }
        }

        uint32_t kernel = HASH_TABLE + text + pool;
        if (early_end - start > kernel) {
            *bank = (struct FastBank){start, start + HASH_TABLE, end, pool - data, end - start - kernel};
            return true;
        }
    }

    return false;
}

bool bindMemory(struct BootMemory* memory, void* block, uint32_t bytes)
{
    if (!block || !memory->bytes || memory->text.start) {
        return false;
    }

    uintptr_t padding = -(uintptr_t)block & (memory->alignment - 1);
    uint32_t payload = memory->bytes - (memory->alignment - 1);
    if (bytes < payload + padding) {
        return false;
    }

    memory->text.start = (uint8_t*)block + padding;
    memory->rodata.start = memory->text.start + memory->text.capacity;
    memory->data.start = memory->rodata.start + memory->rodata.capacity;
    memory->text.used = 0;
    memory->rodata.used = 0;
    memory->data.used = 0;
    return true;
}

struct BootModule* reserveTable(struct BootMemory* memory, size_t count)
{
    uint8_t* address;
    if (!memory->data.start || count >= UINT32_MAX / sizeof(struct BootModule) ||
        !reserve(&memory->data, (count + 1) * sizeof(struct BootModule), LINE, &address)) {
        return NULL;
    }

    return (struct BootModule*)address;
}

bool setChipMemory(struct BootArea* area, uint32_t lower, uint32_t upper)
{
    // Classic reserves the first 64 KiB for low memory. Only the contiguous
    // Chip RAM bank containing that boundary can supply the boot interval.
    if (!area || lower > GRANULE || upper <= GRANULE) {
        return false;
    }

    write32(area->chip_low, GRANULE);
    write32(area->chip_high, upper);
    return true;
}

bool finishMemory(const struct BootMemory* memory, const struct Kernel* kernel)
{
    struct BootArea* area = kernel->boot_area;
    if (!area || !memory->text.start || !memory->text.used || !memory->data.used) {
        return false;
    }

    if (kernel->rodata_size) {
        write32(kernel->rodata_size, memory->rodata.capacity);
    }

    write32(area->text_low, (uint32_t)(uintptr_t)memory->text.start);
    write32(area->text_size, memory->text.capacity);
    write32(area->data_size, memory->rodata.capacity + memory->data.capacity);
    return true;
}
