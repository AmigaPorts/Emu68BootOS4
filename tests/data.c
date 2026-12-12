// SPDX-License-Identifier: MPL-2.0
// Run on AmigaOS to check the native Resident ABI and AmigaDOS FilePart.
#include "loader.h"
#include <exec/resident.h>
#include <stdlib.h>
#include <string.h>

static bool checkData(const char* path, const char* expected, size_t length)
{
    uint8_t bytes[] = {0x41, 0, 0xff, 0x42};
    struct Module* module = calloc(1, sizeof(*module) + strlen(path) + 1);

    if (!module) {
        return false;
    }

    strcpy(module->path, path);
    module->bytes = bytes;
    module->size = length;

    bool loaded = loadData(module);
    bool valid = !loaded && !expected;

    if (loaded && expected) {
        const struct Resident* tag = (const struct Resident*)module->image.start;
        size_t size = sizeof(*tag) + strlen(expected) + 1 + length + 1;
        const uint8_t* payload = module->image.start + size - length - 1;

        valid = module->image.size == size && tag->rt_MatchWord == RTC_MATCHWORD && tag->rt_MatchTag == tag &&
            tag->rt_EndSkip == module->image.start + (size & ~1u) && !tag->rt_Flags && tag->rt_Version == 1 &&
            !tag->rt_Type && !tag->rt_Pri && tag->rt_Name == (const char*)(tag + 1) &&
            tag->rt_IdString == tag->rt_Name && !strcmp(tag->rt_Name, expected) && tag->rt_Init == payload &&
            !memcmp(payload, bytes, length) && !payload[length] && !loadData(module);
    }

    free(module->image.allocation);
    free(module);
    return valid;
}

int main(void)
{
    if (!checkData("SYS:Kickstart/example.config", "example.config", 4) || !checkData("Work:name", "name", 3) ||
        !checkData("plain", "plain", 1) || !checkData("SYS:Kickstart/", NULL, 1) ||
        !checkData("overflow", NULL, UINT32_MAX)) {
        puts("Classic data Resident checks failed");
        return 20;
    }

    puts("Classic data Resident checks passed");
    return 0;
}
