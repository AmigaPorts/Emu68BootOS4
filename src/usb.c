// SPDX-License-Identifier: MPL-2.0
#include "loader.h"
#include <exec/execbase.h>
#include <proto/exec.h>
#include <aros_compat.h>
#include <proto/neptune.h>
#include <libraries/neptune_class.h>

struct Library* NeptuneBase;

// Storage classes can refuse the shutdown when a volume still has open
// files. Ask before removing any controller, including the keyboard's.
static bool ejectVolumes(void)
{
    for (;;) {
        APTR device = NULL;
        IPTR ejectable = 0;
        struct TagItem tags[] = {{DA_CanSafeEject, (ULONG)&ejectable}, {TAG_DONE, 0}};

        psdLockReadPBase();
        while ((device = psdGetNextDevice(device))) {
            if (psdGetAttrsA(PGA_DEVICE, device, tags) != 1) {
                psdUnlockPBase();
                return false;
            }
            if (ejectable) {
                break;
            }
        }
        psdUnlockPBase();

        if (!device) {
            return true;
        }

        char busy[128] = {0};
        IPTR result = psdSafeEjectDevice(device, (STRPTR)busy, sizeof(busy));
        if (result != SAFEEJECT_OK) {
            if (result == SAFEEJECT_BUSY) {
                printf("USB volume in use: %s\n", busy);
            }
            return false;
        }

        // Port disable runs in the hub task. Wait for removal before
        // asking the stack to close the host controller.
        for (unsigned tries = 0;; ++tries) {
            APTR current = NULL;
            psdLockReadPBase();
            do {
                current = psdGetNextDevice(current);
            } while (current && current != device);
            psdUnlockPBase();

            if (!current) {
                break;
            }
            if (tries == 100) {
                return false;
            }
            psdDelayMS(50);
        }
    }
}

bool releaseUsb(void)
{
    Forbid();
    bool present = FindName(&SysBase->LibList, NEPTUNENAME) != NULL;
    Permit();
    if (!present) {
        return true;
    }

    NeptuneBase = OpenLibrary(NEPTUNENAME, NEPTUNE_LIB_MIN_VERSION);
    if (!NeptuneBase) {
        return false;
    }

    if (!ejectVolumes()) {
        CloseLibrary(NeptuneBase);
        return false;
    }

    bool empty = false;
    unsigned previous = ~0U;
    for (;;) {
        struct List* controllers = NULL;
        struct TagItem tags[] = {{PA_HardwareList, (ULONG)&controllers}, {TAG_DONE, 0}};

        psdLockReadPBase();
        psdGetAttrsA(PGA_STACK, NULL, tags);
        struct Node* first = controllers ? controllers->lh_Head : NULL;
        unsigned count = 0;
        for (struct Node* node = first; node && node->ln_Succ; node = node->ln_Succ) {
            ++count;
        }
        psdUnlockPBase();

        if (!first || count >= previous) {
            break;
        }
        if (!count) {
            empty = true;
            break;
        }

        previous = count;
        psdRemHardware(first);
    }
    CloseLibrary(NeptuneBase);
    return empty;
}
