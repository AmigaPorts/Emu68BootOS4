// SPDX-License-Identifier: MPL-2.0
#include "bytes.h"
#include "iso.h"
#include <assert.h>
#include <string.h>

enum { BLOCK = 2048, BLOCKS = 25 };

static uint8_t image[BLOCKS][BLOCK];

static void number(uint8_t* field, uint32_t value)
{
    write32(field + 4, value);
    for (unsigned i = 0; i < 4; ++i) {
        field[i] = field[7 - i];
    }
}

static size_t record(uint8_t* p, unsigned block, unsigned size, bool directory, const char* name)
{
    size_t length = strlen(name);
    p[0] = 33 + length + !(length & 1);
    number(p + 2, block);
    number(p + 10, size);
    p[25] = directory ? 2 : 0;
    p[28] = p[31] = 1;
    p[32] = length;
    memcpy(p + 33, name, length);
    return p[0];
}

static void check(const char* label, size_t bytes, bool expected)
{
    FILE* file = tmpfile();
    assert(file && fwrite(image, 1, bytes, file) == bytes);

    struct Layout layout = {0};
    assert(readIsoLayout(file, "Kickstart/KickLayout-A1200", label, &layout) == expected);
    fclose(file);

    if (expected) {
        assert(layout.kernel->size == 4 && !memcmp(layout.kernel->bytes, "TEST", 4));
        assert(layout.first && !layout.first->next && layout.first->size == 3);
        assert(!memcmp(layout.first->bytes, "ATA", 3));
    }

    freeLayout(&layout);
}

int main(void)
{
    uint8_t* pvd = image[16];
    memcpy(pvd, "\1CD001\1", 7);
    number(pvd + 80, BLOCKS);
    pvd[129] = pvd[130] = 8;
    record(pvd + 156, 17, BLOCK, true, ".");
    record(image[17], 18, BLOCK, true, "SYSTEM");
    size_t offset = record(image[18], 19, 2 * BLOCK, true, "Kickstart");
    record(image[18] + offset, 21, BLOCK, true, "C");

    // The last line has no newline. Do not parse the following bytes as layout data.
    const char text[] = "LABEL Default\r\nEXEC Kickstart/kernel\nMODULE C:ATA3.driver";
    memcpy(image[22], text, sizeof(text) - 1);
    memcpy(image[22] + sizeof(text) - 1, "\nMODULE missing\n", 16);
    record(image[19], 22, sizeof(text) - 1, false, "KICKLAYOUT-A1200;1");
    record(image[20], 23, 4, false, "KERNEL.;1");
    record(image[21], 24, 3, false, "ATA3.driver");
    memcpy(image[23], "TEST", 4);
    memcpy(image[24], "ATA", 3);

    check("Default", sizeof(image), true);
    check("Other", sizeof(image), false);
    check("Default", sizeof(image) - 1, false);
    image[20][2] ^= 1;
    check("Default", sizeof(image), false);
    number(image[20] + 2, BLOCKS);
    check("Default", sizeof(image), false);
    number(image[20] + 2, 23);
    image[20][32] = 255;
    check("Default", sizeof(image), false);
    return 0;
}
