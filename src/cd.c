// SPDX-License-Identifier: MPL-2.0
#include "cd.h"
#include <string.h>
#include <strings.h>

// diskboot names optical devices CD0, CD1, ... . The 68k DOS path has
// a colon, but the BootDevice text module contains the name without it.
static bool cdName(const char* device, char name[16])
{
    if (strncasecmp(device, "CD", 2)) {
        return false;
    }

    size_t digits = strspn(device + 2, "0123456789");
    if (!digits || digits > 12 || strcmp(device + 2 + digits, ":")) {
        return false;
    }

    memcpy(name, "CD", 2);
    memcpy(name + 2, device + 2, digits);
    name[2 + digits] = 0;
    return true;
}

static FILE* openFromRoot(const char* device, const char* prefix, const char* path)
{
    char full[256];
    int length = snprintf(full, sizeof(full), "%s%s%s", device, prefix, path);
    if (length <= 0 || (size_t)length >= sizeof(full)) {
        return NULL;
    }

    return fopen(full, "rb");
}

FILE* openCdFile(const char* device, const char* path, bool external)
{
    char name[16];
    if (!cdName(device, name)) {
        return NULL;
    }

    if (!strncasecmp(path, device, strlen(device))) {
        return fopen(path, "rb");
    }

    // Follow the Classic boot floppy's assigns without changing the caller's
    // SYS: or C:. Only a user-supplied layout can refer to other volumes.
    if (!strncasecmp(path, "C:", 2)) {
        return openFromRoot(device, "System/C/", path + 2);
    }
    if (!strncasecmp(path, "SYS:", 4)) {
        path += 4;
    } else if (strchr(path, ':')) {
        return external ? fopen(path, "rb") : NULL;
    }

    return openFromRoot(device, "System/", path);
}

bool prepareCdBoot(const char* device, struct Layout* layout)
{
    char name[16];
    if (!cdName(device, name)) {
        return false;
    }

    static const char* const files[] = {
        "S/Startup-Sequence", "System/S/Startup-Sequence", "System/S/User-Startup",
        "Installation-Support/startprefs.bat", "AmigaOS4.1-Installation"
    };

    for (unsigned i = 0; i < sizeof(files) / sizeof(files[0]); ++i) {
        FILE* file = openFromRoot(device, "", files[i]);
        if (!file) {
            printf("Cannot open %s%s\n", device, files[i]);
            return false;
        }
        fclose(file);
    }

    // The Classic bootmenu documentation specifies a case-sensitive data
    // module containing the preferred DOS device name followed by a newline.
    size_t length = strlen(name);
    name[length] = '\n';
    if (!appendDataModule(layout, "BootDevice", name, length + 1)) {
        puts("Cannot set BootDevice. Check for a duplicate in the KickLayout.");
        return false;
    }

    printf("Classic installation CD. OS4 must mount %s through its own CD driver.\n", device);
    return true;
}
