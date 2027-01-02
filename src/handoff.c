// SPDX-License-Identifier: MPL-2.0
#include "loader.h"
#include "cd.h"
#include "handoff.h"
#include <devices/newstyle.h>
#include <devices/timer.h>
#include <proto/dos.h>
#include <proto/exec.h>
#include <proto/powerpc.h>
#include <string.h>
#include <strings.h>

#define __NOLIBBASE__
#include <proto/devicetree.h>

// The generated binary contains only the position-independent PPC entry code.
extern unsigned char Emu68Handoff[] __attribute__((aligned(4)));
#include "Emu68Handoff.h"

_Static_assert(sizeof(Emu68Handoff) && sizeof(Emu68Handoff) % 4 == 0, "Invalid PPC entry code");

APTR PowerPCBase;

static volatile UBYTE ppcReady;
static volatile UBYTE handoffState;
static bool routePaula;

// Only PiStorm has Amiga interrupt lines to hand over. A PC uses its
// interrupt controller and must leave the 68k interrupt routing alone.
static bool hasPaula(void)
{
    APTR DeviceTreeBase = OpenResource("devicetree.resource");
    if (!DeviceTreeBase) {
        return false;
    }

    APTR key = DT_OpenKey((CONST_STRPTR)"/emu68");
    if (!key) {
        return false;
    }

    bool found = false;
    APTR property = DT_FindProperty(key, (CONST_STRPTR)"variant");
    if (property) {
        const char* name = (const char*)DT_GetPropValue(property);
        ULONG size = DT_GetPropLen(property);
        if (name && size && name[size - 1] == 0) {
            found = !strcmp(name, "pistorm") || !strcmp(name, "pistorm16") ||
                    !strcmp(name, "pistorm32lite");
        }
    }

    DT_CloseKey(key);
    return found;
}

// Check the selected layout before AmigaDOS requests any PC driver volumes.
bool checkCdHardware(const struct Layout* layout)
{
    if (!hasPaula()) {
        return true;
    }

    for (const struct Module* module = layout->first; module; module = module->next) {
        const char* name = (const char*)FilePart((CONST_STRPTR)module->path);
        if (!strcasecmp(name, "apic.intc.kmod")) {
            puts("This KickLayout requires a PC APIC. PiStorm uses Paula.");
            puts("Select the CD's Kickstart/KickLayout-A1200 or Kickstart/KickLayout-A4000 as appropriate.");
            return false;
        }
    }

    return true;
}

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

    if (routePaula) {
        // Mask Paula before routing its level to the PPC. OS4 enables the
        // sources it owns. Do not acknowledge pending requests in either CPU.
        // JITCTRL2 bits 29 and 30 clear on writing one, bit 31 rings the PPC.
        __asm__ volatile (
            "move.w #0x7fff,0xdff09a\n\t"
            ".word 0x4e7a,0x01e0\n\t"  // MOVEC JITCTRL2,D0
            "andi.l #0x1fffffff,%%d0\n\t"
            "ori.l #0x10000000,%%d0\n\t"  // JC2F_DISOWN_IPL
            ".word 0x4e7b,0x01e0"  // MOVEC D0,JITCTRL2
            : : : "d0", "cc", "memory");
    }

    handoffState = HANDOFF_START;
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
    args.PP_Regs[3] = (ULONG)&handoffState;

    // Create the PPC task while all 68k services are still available.
    // It cannot enter the kernel until stopM68k releases it.
    routePaula = hasPaula();
    ppcReady = 0;
    handoffState = HANDOFF_WAIT;
    puts("Starting AmigaOS 4 Classic...");
    fflush(stdout);
    CacheClearU();
    LONG result = RunPPC(&args);
    if (result != PPERR_SUCCESS) {
        printf("Cannot start PowerPC handoff (%ld)\n", result);
        return;
    }

    while (!ppcReady) {
        Delay(1);
    }

    if (!releaseUsb()) {
        // The task still uses our entry code and the caller's PPCArgs.
        handoffState = HANDOFF_CANCEL;
        WaitForPPC(&args);
        puts("USB shutdown failed");
        return;
    }

    Forbid();
    stopTimer();
    Supervisor((APTR)stopM68k);
}
