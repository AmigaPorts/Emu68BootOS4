// SPDX-License-Identifier: MPL-2.0
#include <exec/types.h>
#include <powerpc/powerpc_protos.h>
#include "../handoff.h"

// RunPPC supplies the library base in r3 and the relocated reset vector in r4.
// After disabling address translation the kernel must own the CPU. Keep the
// branch in the same instruction sequence so there are no intervening loads.
void enterKernel(struct Library* PowerPCBase, APTR resetVector, volatile UBYTE* ready, volatile UBYTE* state)
{
    ULONG previous = Super();

    *ready = 1;
    while (*state == HANDOFF_WAIT) {
    }

    if (*state != HANDOFF_START) {
        User(previous);
        return;
    }

    const ULONG msr = 1UL << 6; // Exception prefix high, translation and interrupts off.
    __asm__ volatile ("sync; mtmsr %0; isync; mtctr %1; bctr"
                      : : "r"(msr), "r"(resetVector) : "memory", "ctr");
    __builtin_unreachable();
}
