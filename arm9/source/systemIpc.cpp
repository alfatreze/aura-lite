#include "common.h"
#include <nds/arm9/video.h>
#include <nds/memory.h>
#include <libtwl/rtos/rtosEvent.h>
#include <libtwl/rtos/rtosMutex.h>
#include <libtwl/ipc/ipcFifoSystem.h>
#include "core/Environment.h"
#include "ipcChannels.h"
#include "systemIpcCommand.h"
#include "systemIpc.h"

namespace
{
    rtos_mutex_t sMutex;
    rtos_event_t sEvent;
    volatile u32 sResponse = 0;

    void ipcMessageHandler(u32 channel, u32 data, void* arg)
    {
        (void)channel;
        (void)arg;
        sResponse = data;
        rtos_signalEvent(&sEvent);
    }

    u32 sendSyncCommand(u32 cmd)
    {
        u32 result = 0;
        rtos_lockMutex(&sMutex);
        {
            rtos_clearEvent(&sEvent);
            ipc_sendFifoMessage(IPC_CHANNEL_SYSTEM, cmd);
            rtos_waitEvent(&sEvent, false, true);
            result = sResponse;
        }
        rtos_unlockMutex(&sMutex);
        return result;
    }

    u8 decodeBacklight(u32 raw, u8* outMaxLevel)
    {
        bool isDsiScale = (raw & 0x10) != 0;
        if (outMaxLevel)
        {
            *outMaxLevel = isDsiScale ? 4 : 3;
        }
        return static_cast<u8>(raw & 0x0F);
    }
}

void sys_ipcInit()
{
    rtos_createMutex(&sMutex);
    rtos_createEvent(&sEvent);
    ipc_setChannelHandler(IPC_CHANNEL_SYSTEM, ipcMessageHandler, nullptr);
}

u8 sys_getBatteryStatus()
{
    return static_cast<u8>(sendSyncCommand(SYS_IPC_CMD_GET_BATTERY));
}

u8 sys_getBacklightLevel(u8* outMaxLevel)
{
    return decodeBacklight(sendSyncCommand(SYS_IPC_CMD_GET_BACKLIGHT), outMaxLevel);
}

u8 sys_cycleBacklightLevel(u8* outMaxLevel)
{
    return decodeBacklight(sendSyncCommand(SYS_IPC_CMD_CYCLE_BACKLIGHT), outMaxLevel);
}

bool sys_hasSlot2Gba()
{
    if (Environment::IsDsiMode())
        return false;

    u16 prevExmem = REG_EXMEMCNT;
    REG_EXMEMCNT &= ~ARM7_OWNS_ROM;
    bool present = (*(vu8*)0x080000B2) == 0x96 && (*(vu32*)0x08000004) == 0x51AEFF24;
    REG_EXMEMCNT = prevExmem;
    return present;
}

void sys_bootSlot2Gba()
{
    REG_MASTER_BRIGHT = 0x401F;
    REG_MASTER_BRIGHT_SUB = 0x401F;
    VBlank::Wait();
    REG_DISPCNT = 0;
    REG_DISPCNT_SUB = 0;
    REG_EXMEMCNT |= ARM7_OWNS_ROM | ARM7_OWNS_CARD;
    sendSyncCommand(SYS_IPC_CMD_BOOT_SLOT2_GBA);
    while (true);
}
