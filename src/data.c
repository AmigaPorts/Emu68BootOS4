// SPDX-License-Identifier: MPL-2.0
#include "loader.h"
#include <exec/resident.h>
#include <proto/dos.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(sizeof(struct Resident) == 26, "Classic Resident layout required");

bool loadData(struct Module* module)
{
    const char* name = (const char*)FilePart((CONST_STRPTR)module->path);
    if (!name || !*name || module->image.start || !module->bytes) {
        return false;
    }

    size_t name_size = strlen(name) + 1;
    size_t overhead = sizeof(struct Resident) + name_size + 1;

    if (module->size > UINT32_MAX - overhead) {
        return false;
    }

    size_t size = overhead + module->size;
    struct Image image = {.size = size, .format = IMAGE_DATA};
    if (!placeImage(module->memory, &image, 4)) {
        return false;
    }

    module->image = image;
    struct Resident* resident = (struct Resident*)image.start;
    if (!resident) {
        return true;
    }

    // Classic data modules carry their name and a NUL-terminated payload
    // immediately after the Resident. rt_Init points to data, never code.
    char* label = (char*)(resident + 1);
    uint8_t* payload = (uint8_t*)label + name_size;

    memcpy(label, name, name_size);
    memcpy(payload, module->bytes, module->size);

    resident->rt_MatchWord = RTC_MATCHWORD;
    resident->rt_MatchTag = resident;
    resident->rt_EndSkip = (uint8_t*)resident + (size & ~(size_t)1);
    resident->rt_Version = 1;
    resident->rt_Name = label;
    resident->rt_IdString = label;
    resident->rt_Init = payload;

    return true;
}
