#include "common.h"
#include <string.h>
#include <nds/arm9/cache.h>
#include "libtwl/rtos/rtosEvent.h"
#include "libtwl/rtos/rtosMutex.h"
#include "libtwl/ipc/ipcFifoSystem.h"
#include "ipcChannels.h"
#include "dsiSdIpcCommand.h"
#include "dsiSdIpc.h"

static rtos_mutex_t sMutex;
static rtos_event_t sEvent;

alignas(32) static dsisd_ipc_cmd_t sIpcCommand;

alignas(32) static u8 sTempBuffers[2][512];

static volatile u32 sLastResponse = 0;

static void ipcMessageHandler(u32 channel, u32 data, void* arg)
{
    (void)channel;
    (void)arg;
    sLastResponse = data;
    rtos_signalEvent(&sEvent);
}

void dsisd_init()
{
    rtos_createMutex(&sMutex);
    rtos_createEvent(&sEvent);
    ipc_setChannelHandler(IPC_CHANNEL_DSI_SD, ipcMessageHandler, nullptr);
}

static u32 readSectorsCacheAligned(void* buffer, u32 sector, u32 count)
{
    u8* dst = static_cast<u8*>(buffer);
    u32 remaining = count;
    u32 curSector = sector;
    while (remaining > 0)
    {
        const u32 chunk = (remaining > 0xFFFFu) ? 0xFFFFu : remaining;
        sLastResponse = 1;
        sIpcCommand.cmd = DSI_SD_IPC_CMD_READ_SECTORS;
        sIpcCommand.buffer = dst;
        sIpcCommand.sector = curSector;
        sIpcCommand.count = chunk;
        DC_InvalidateRange(dst, 512 * chunk);
        rtos_clearEvent(&sEvent);
        DC_FlushRange(&sIpcCommand, sizeof(sIpcCommand));
        ipc_sendFifoMessage(IPC_CHANNEL_DSI_SD, (u32)&sIpcCommand >> 2);
        rtos_waitEvent(&sEvent, false, true);
        const u32 err = sLastResponse;
        if (err != 0)
            return err;
        dst += 512 * chunk;
        curSector += chunk;
        remaining -= chunk;
    }
    return 0;
}

static u32 readSectorsNotCacheAligned(void* buffer, u32 sector, u32 count)
{
    rtos_clearEvent(&sEvent);
    sIpcCommand.cmd = DSI_SD_IPC_CMD_READ_SECTORS;
    sIpcCommand.count = 1;
    // not cache aligned, use a temp buffer
    DC_InvalidateRange(sTempBuffers[0], 512);
    for (u32 i = 0; i < count; i++)
    {
        sLastResponse = 1;
        sIpcCommand.buffer = sTempBuffers[i & 1];
        sIpcCommand.sector = sector + i;
        DC_FlushRange(&sIpcCommand, sizeof(sIpcCommand));
        ipc_sendFifoMessage(IPC_CHANNEL_DSI_SD, (u32)&sIpcCommand >> 2);
        if (i != 0)
        {
            memcpy(static_cast<u8*>(buffer) + 512 * (i - 1), sTempBuffers[(i - 1) & 1], 512);
        }
        if (i != count - 1)
        {
            DC_InvalidateRange(sTempBuffers[(i + 1) & 1], 512);
        }
        rtos_waitEvent(&sEvent, false, true);
        const u32 err = sLastResponse;
        if (err != 0)
            return err;
    }
    memcpy(static_cast<u8*>(buffer) + 512 * (count - 1), sTempBuffers[(count - 1) & 1], 512);
    return 0;
}

extern "C" u32 dsisd_readSectors(void* buffer, u32 sector, u32 count)
{
    // LOG_TRACE("dsisd_readSectors %p, %d, %d\n", buffer, sector, count);
    if (count == 0)
        return 0;
    u32 err = 0;
    rtos_lockMutex(&sMutex);
    {
        if ((u32)(uintptr_t)buffer & 0x1F)
        {
            LOG_DEBUG("unaligned\n");
            err = readSectorsNotCacheAligned(buffer, sector, count);
        }
        else
        {
            err = readSectorsCacheAligned(buffer, sector, count);
        }
    }
    rtos_unlockMutex(&sMutex);
    return err;
}

static u32 writeSectorsCacheAligned(const void* buffer, u32 sector, u32 count)
{
    const u8* src = static_cast<const u8*>(buffer);
    u32 remaining = count;
    u32 curSector = sector;
    while (remaining > 0)
    {
        const u32 chunk = (remaining > 0xFFFFu) ? 0xFFFFu : remaining;
        sLastResponse = 1;
        sIpcCommand.cmd = DSI_SD_IPC_CMD_WRITE_SECTORS;
        sIpcCommand.buffer = (void*)src;
        sIpcCommand.sector = curSector;
        sIpcCommand.count = chunk;
        DC_FlushRange(src, 512 * chunk);
        rtos_clearEvent(&sEvent);
        DC_FlushRange(&sIpcCommand, sizeof(sIpcCommand));
        ipc_sendFifoMessage(IPC_CHANNEL_DSI_SD, (u32)&sIpcCommand >> 2);
        rtos_waitEvent(&sEvent, false, true);
        const u32 err = sLastResponse;
        if (err != 0)
            return err;
        src += 512 * chunk;
        curSector += chunk;
        remaining -= chunk;
    }
    return 0;
}

static u32 writeSectorsNotCacheAligned(const void* buffer, u32 sector, u32 count)
{
    rtos_clearEvent(&sEvent);
    sIpcCommand.cmd = DSI_SD_IPC_CMD_WRITE_SECTORS;
    sIpcCommand.count = 1;
    // not cache aligned, use a temp buffer
    memcpy(sTempBuffers[0], static_cast<const u8*>(buffer), 512);
    DC_FlushRange(sTempBuffers[0], 512);
    for (u32 i = 0; i < count; i++)
    {
        sLastResponse = 1;
        sIpcCommand.buffer = sTempBuffers[i & 1];
        sIpcCommand.sector = sector + i;
        DC_FlushRange(&sIpcCommand, sizeof(sIpcCommand));
        ipc_sendFifoMessage(IPC_CHANNEL_DSI_SD, (u32)&sIpcCommand >> 2);
        if (i != count - 1)
        {
            memcpy(sTempBuffers[(i + 1) & 1], static_cast<const u8*>(buffer) + 512 * (i + 1), 512);
            DC_FlushRange(sTempBuffers[(i + 1) & 1], 512);
        }
        rtos_waitEvent(&sEvent, false, true);
        const u32 err = sLastResponse;
        if (err != 0)
            return err;
    }
    return 0;
}

extern "C" u32 dsisd_writeSectors(const void* buffer, u32 sector, u32 count)
{
    // LOG_TRACE("dsisd_writeSectors %p, %d, %d\n", buffer, sector, count);
    if (count == 0)
        return 0;
    u32 err = 0;
    rtos_lockMutex(&sMutex);
    {
        if ((u32)(uintptr_t)buffer & 0x1F)
        {
            LOG_DEBUG("unaligned\n");
            err = writeSectorsNotCacheAligned(buffer, sector, count);
        }
        else
        {
            err = writeSectorsCacheAligned(buffer, sector, count);
        }
    }
    rtos_unlockMutex(&sMutex);
    return err;
}

extern "C" u32 dsisd_sync(void)
{
    u32 err = 0;
    rtos_lockMutex(&sMutex);
    {
        sLastResponse = 1;
        sIpcCommand.cmd = DSI_SD_IPC_CMD_SYNC;
        sIpcCommand.buffer = nullptr;
        sIpcCommand.sector = 0;
        sIpcCommand.count = 0;
        rtos_clearEvent(&sEvent);
        DC_FlushRange(&sIpcCommand, sizeof(sIpcCommand));
        ipc_sendFifoMessage(IPC_CHANNEL_DSI_SD, (u32)&sIpcCommand >> 2);
        rtos_waitEvent(&sEvent, false, true);
        err = sLastResponse;
    }
    rtos_unlockMutex(&sMutex);
    return err;
}