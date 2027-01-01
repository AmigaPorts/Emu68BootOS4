// SPDX-License-Identifier: MPL-2.0
#include "cd.h"
#include <assert.h>
#include <string.h>

// The host test runs in a private directory with AmigaDOS-style filenames.
static void checkFile(const char* path, bool external, int expected)
{
    FILE* file = openCdFile("CD0:", path, external);
    if (expected) {
        assert(file && fgetc(file) == expected);
        fclose(file);
    } else {
        assert(!file);
    }
}

static const struct Module* findModule(const struct Layout* layout, const char* path)
{
    for (const struct Module* module = layout->first; module; module = module->next) {
        if (!strcmp(module->path, path)) {
            return module;
        }
    }

    return NULL;
}

static void checkInstallLayout(void)
{
    FILE* file = openCdFile("CD0:", "UT0:KickLayout-CD", true);
    assert(file);
    struct Layout layout = {0};
    assert(readLayout(file, "Default", &layout));
    fclose(file);

    checkFile(layout.kernel->path, true, 'k');
    assert(prepareCdBoot("CD0:", &layout));

    // The 68k loader can read the disc even if OS4 lacks a driver to reopen it.
    assert(findModule(&layout, "Kickstart/CDFileSystem"));
    assert(findModule(&layout, "Kickstart/diskboot.kmod"));
    assert(findModule(&layout, "UT0:sata.device.kmod"));
    assert(findModule(&layout, "UT0:PCDisplay.kmod"));
    assert(findModule(&layout, "UT0:VirtioMonitor.kmod"));

    const struct Module* config = findModule(&layout, "UT0:diskboot.config");
    assert(config);
    file = openCdFile("CD0:", config->path, true);
    assert(file);
    char line[64];
    assert(fgets(line, sizeof(line), file) && !strcmp(line, "sata.device 2 2\n"));
    fclose(file);

    const struct Module* device = findModule(&layout, "BootDevice");
    assert(device && device->data_only && device->size == 4 && !memcmp(device->bytes, "CD0\n", 4));
    freeLayout(&layout);
}

int main(void)
{
    checkInstallLayout();
    checkFile("Kickstart/kernel", false, 'k');
    checkFile("SYS:Kickstart/kernel", false, 'k');
    checkFile("CD0:System/Kickstart/kernel", false, 'k');
    checkFile("CD1:System/Kickstart/kernel", false, 0);
    checkFile("C:ATA3.driver", false, 'a');
    checkFile("C:ATA3.driver", true, 'a');
    checkFile("UT0:sata.device.kmod", false, 0);
    checkFile("UT0:sata.device.kmod", true, 's');
    assert(!openCdFile("DH0:", "Kickstart/kernel", false));
    assert(!openCdFile("CD0:other/", "Kickstart/kernel", false));
    assert(!openCdFile("CD:", "Kickstart/kernel", false));

    struct Layout layout = {0};
    FILE* file = tmpfile();
    assert(file);
    fputs("LABEL Default\nEXEC Kickstart/kernel\n", file);
    rewind(file);
    assert(readLayout(file, "Default", &layout));
    fclose(file);
    assert(!prepareCdBoot("CD1:", &layout));
    assert(!layout.first);
    assert(prepareCdBoot("CD0:", &layout));
    assert(layout.first && !layout.first->next && layout.first->data_only);
    assert(!strcmp(layout.first->path, "BootDevice"));
    assert(layout.first->size == 4 && !memcmp(layout.first->bytes, "CD0\n", 4));
    assert(!prepareCdBoot("CD0:", &layout) && !layout.first->next);
    freeLayout(&layout);
    return 0;
}
