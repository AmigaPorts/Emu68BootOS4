// SPDX-License-Identifier: MPL-2.0
#include "loader.h"
#include <devices/newstyle.h>
#include <devices/timer.h>
#include <proto/exec.h>
#include <proto/powerpc.h>

// The generated binary contains only the position-independent PPC entry code.
extern unsigned char Emu68Handoff[] __attribute__((aligned(4)));
#include "Emu68Handoff.h"

_Static_assert(sizeof(Emu68Handoff) && sizeof(Emu68Handoff) % 4 == 0, "Invalid PPC entry code");

APTR PowerPCBase;

static volatile UBYTE ppcReady;
static volatile UBYTE m68kStopped;

// Query the running timer. Classic timer devices need not implement CMD_STOP.
static bool canStopTimer(struct IOStdReq* io)
{
    struct NSDeviceQueryResult query = {0};
    io->io_Command = NSCMD_DEVICEQUERY;
    io->io_Data = &query;
    io->io_Length = sizeof(query);

    if (DoIO((struct IORequest*)io) || io->io_Actual < sizeof(query) ||
        query.nsdqr_DevQueryFormat != 0 || query.nsdqr_DeviceType != NSDEVTYPE_TIMER ||
        !query.nsdqr_SupportedCommands) {
        return false;
    }

    for (const UWORD* command = query.nsdqr_SupportedCommands; *command; ++command) {
        if (*command == CMD_STOP) {
            return true;
        }
    }

    return false;
}

static void stopTimer(void)
{
    struct MsgPort* port = CreateMsgPort();
    if (!port) {
        return;
    }

    struct IOStdReq io = {0};
    io.io_Message.mn_ReplyPort = port;
    io.io_Message.mn_Length = sizeof(io);

    if (!OpenDevice(TIMERNAME, UNIT_MICROHZ, (struct IORequest*)&io, 0)) {
        if (canStopTimer(&io)) {
            io.io_Command = CMD_STOP;
            io.io_Data = NULL;
            io.io_Length = 0;
            DoIO((struct IORequest*)&io);
        }

        CloseDevice((struct IORequest*)&io);
    }

    DeleteMsgPort(port);
}

// OS4 takes over Chip RAM, including the 68k exception vectors and Exec data.
// Do not return to Exec or use its stack once the PPC has been released.
static void stopM68k(void)
{
    __asm__ volatile ("move.w #0x2700,%%sr" : : : "memory");
    m68kStopped = 1;
    for (;;) {
        __asm__ volatile ("stop #0x2700" : : : "memory");
    }
}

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
    args.PP_Flags = PPF_LINEAR | PPF_ASYNC;
    args.PP_Regs[0] = (ULONG)PowerPCBase;
    args.PP_Regs[1] = (ULONG)resetVector;
    args.PP_Regs[2] = (ULONG)&ppcReady;
    args.PP_Regs[3] = (ULONG)&m68kStopped;

    puts("Starting AmigaOS 4 Classic...");
    fflush(stdout);
    if (!releaseUsb()) {
        puts("USB shutdown failed");
        return;
    }

    CacheClearU();
    LONG result = RunPPC(&args);
    if (result != PPERR_SUCCESS) {
        printf("Cannot start PowerPC handoff (%ld)\n", result);
        return;
    }

    // Keep 68k scheduling and interrupts available while powerpc.library
    // creates its task. Only the supervisor entry can authorize the takeover.
    while (!ppcReady) {
    }

    Forbid();
    stopTimer();
    Supervisor((APTR)stopM68k);
}
