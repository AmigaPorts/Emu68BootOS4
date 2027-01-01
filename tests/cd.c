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

int main(void)
{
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
