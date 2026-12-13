// SPDX-License-Identifier: MPL-2.0
#include "loader.h"
#include <proto/exec.h>
#include <proto/powerpc.h>

// The generated binary contains only the position-independent PPC entry code.
extern unsigned char Emu68Handoff[] __attribute__((aligned(4)));
#include "Emu68Handoff.h"

_Static_assert(sizeof(Emu68Handoff) && sizeof(Emu68Handoff) % 4 == 0, "Invalid PPC entry code");

APTR PowerPCBase;

bool openPowerPC(void)
{
    PowerPCBase = OpenLibrary(POWERPCNAME, 15);
    return PowerPCBase != NULL;
}

void closePowerPC(void)
{
    if (PowerPCBase) {
        CloseLibrary(PowerPCBase);
    }
}

void startPowerPC(uint8_t* resetVector)
{
    struct PPCArgs args = {0};
    args.PP_Code = Emu68Handoff;
    args.PP_Flags = PPF_LINEAR;
    args.PP_Regs[0] = (ULONG)PowerPCBase;
    args.PP_Regs[1] = (ULONG)resetVector;

    puts("Starting AmigaOS 4 Classic...");
    fflush(stdout);
    CacheClearU();
    LONG result = RunPPC(&args);

    printf("PowerPC handoff returned unexpectedly (%ld)\n", result);
}
