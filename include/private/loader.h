// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#ifdef ENABLE_PPC_HANDOFF
bool openPowerPC(void);
void closePowerPC(void);
bool releaseUsb(void);
void startPowerPC(uint8_t* resetVector);
#endif

enum ImageFormat { IMAGE_ELF, IMAGE_HUNK, IMAGE_DATA };

// Classic data modules contain a Resident, a terminated name and a terminated payload.
enum { CLASSIC_RESIDENT_SIZE = 26, DATA_OVERHEAD = CLASSIC_RESIDENT_SIZE + 2 };

struct Region {
    uint8_t* start;
    uint32_t used;
    uint32_t capacity;
};

struct BootMemory {
    struct Region text;
    struct Region rodata;
    struct Region data;
    uint32_t alignment;
    uint32_t bytes;
    bool classic_boot_bank;
};

struct FastBank {
    uint32_t lower;
    uint32_t text;
    uint32_t upper;
    uint32_t kernel_size;
    uint32_t page_size;
};

struct Image {
    void* allocation;
    uint8_t* start;
    uint8_t* entry;
    uint32_t size;
    uint32_t relocations;
    uint32_t text_size;
    uint32_t rodata_size;
    enum ImageFormat format;
    uint8_t* rodata;
    uint8_t* data;
};

struct Module {
    struct Module* next;
    uint8_t* bytes;
    size_t size;
    struct Image image;
    struct BootMemory* memory;
    bool data_only;
    char path[];
};

struct Layout {
    struct Module* kernel;
    struct Module* first;
    struct BootModule* table;
    struct BootMemory memory;
};

// Both Classic boot area pointers refer to this same array. Some longwords
// have only word alignment, so do not use native longword accesses.
struct BootModule {
    char name[192];
    uint8_t rodata[4];
    uint8_t rodata_size[4];
    uint8_t flags[2];
    uint8_t text_size[4];
    uint8_t data_size[4];
    uint8_t text[4];
    uint8_t data[4];
    uint8_t reserved[12];
};

// Classic boot parameters are big-endian and use 32-bit guest addresses.
struct BootArea {
    uint8_t initial_pc[4];
    uint8_t console_put[4];
    uint8_t console_get[4];
    uint8_t initial_stack[4];
    uint8_t eclock_frequency[4];
    uint8_t timebase_lower[4];
    uint8_t timebase_upper[4];
    uint8_t flush_buffer[4];
    uint8_t flush_buffer_size[4];
    uint8_t chip_low[4];
    uint8_t chip_high[4];
    uint8_t main_low[4];
    uint8_t main_high[4];
    uint8_t text_low[4];
    uint8_t text_size[4];
    uint8_t data_size[4];
    uint8_t kernel_memory_size[4];
    uint8_t page_size[4];
    char command_line[256];
    uint8_t kernel_module_list[4];
    uint8_t module_array[4];
    uint8_t module_count[4];
};

struct Kernel {
    struct BootArea* boot_area;
    uint8_t* reset_vector;
    uint32_t reset_size;
    uint8_t* entry;
    uint8_t* console_put;
    uint8_t* console_get;
    uint8_t* rodata_size;
};

bool placeImage(struct BootMemory* memory, struct Image* image, uint32_t alignment);
bool planMemory(struct BootMemory* memory, size_t entries);
bool classicBootBankRequired(const struct Module* kernel);
bool planFastBank(const struct BootMemory* memory, uint32_t lower, uint32_t upper, struct FastBank* bank);
bool bindMemory(struct BootMemory* memory, void* block, uint32_t bytes);
bool setChipMemory(struct BootArea* area, uint32_t lower, uint32_t upper);
bool finishMemory(const struct BootMemory* memory, const struct Kernel* kernel);
struct BootModule* reserveTable(struct BootMemory* memory, size_t count);

bool readLayout(FILE* file, const char* label, struct Layout* layout);
bool needsDeviceTree(const struct Layout* layout);
bool appendDeviceTree(struct Layout* layout, void* resource);
bool appendDataModule(struct Layout* layout, const char* name, const void* bytes, size_t size);
bool prepareModules(struct Layout* layout, struct BootArea* area);
void freeLayout(struct Layout* layout);
bool loadElf(struct Module* module);
bool loadHunk(struct Module* module);
bool loadData(struct Module* module);
bool loadKernel(struct Module* module, struct Kernel* kernel);
bool prepareBootArea(const struct Kernel* kernel, uint32_t eclock_frequency, const char* command_line);
