#include "common.h"
#include <string.h>
#include <nds/memory.h>
#include <nds/arm9/cache.h>
#include <nds/arm9/dldi_asm.h>
#include "aura/pico_loader_header.h"
#include "libtwl/rtos/rtosEvent.h"
#include "libtwl/rtos/rtosMutex.h"
#include "libtwl/ipc/ipcFifoSystem.h"
#include "ipcChannels.h"
#include "dldiIpcCommand.h"
#include "dldiIpc.h"

extern u8 gDldiStub[];

namespace
{
    constexpr size_t kArm9DldiCap = 16u * 1024u;
    constexpr size_t kArm7DldiCap = 16u * 1024u;
}

static rtos_mutex_t sMutex;
static rtos_event_t sEvent;

alignas(32) static dldi_ipc_cmd_t sIpcCommand;

alignas(32) static u8 sTempBuffers[2][512];

static volatile u32 sLastResponse = 0;

static void ipcMessageHandler(u32 channel, u32 data, void* arg)
{
    (void)channel;
    (void)arg;
    sLastResponse = data;
    rtos_signalEvent(&sEvent);
}

static bool setup()
{
    size_t copyBytes = 0;
    if (!pload_validate_dldi_bounds(gDldiStub, kArm9DldiCap, kArm7DldiCap, &copyBytes))
    {
        return false;
    }

    u32 dldiFeatures = *(vu32*)(gDldiStub + 0x64);
    if (dldiFeatures & FEATURE_SLOT_NDS)
    {
        REG_EXMEMCNT |= (1 << 11); // slot 1 to arm7
    }
    if (dldiFeatures & FEATURE_SLOT_GBA)
    {
        REG_EXMEMCNT |= (1 << 7); // slot 2 to arm7
    }
    sLastResponse = 0;
    sIpcCommand.cmd = DLDI_IPC_CMD_SETUP;
    sIpcCommand.buffer = gDldiStub;
    sIpcCommand.sector = 0;
    sIpcCommand.count = static_cast<u32>(copyBytes);
    rtos_clearEvent(&sEvent);
    DC_FlushRange(gDldiStub, copyBytes);
    DC_FlushRange(&sIpcCommand, sizeof(sIpcCommand));
    ipc_sendFifoMessage(IPC_CHANNEL_DLDI, (u32)&sIpcCommand >> 2);
    rtos_waitEvent(&sEvent, false, true);
    return sLastResponse != 0;
}

bool dldi_init()
{
    rtos_createMutex(&sMutex);
    rtos_createEvent(&sEvent);
    ipc_setChannelHandler(IPC_CHANNEL_DLDI, ipcMessageHandler, nullptr);
    return setup();
}

static bool readSectorsCacheAligned(void* buffer, u32 sector, u32 count)
{
    sLastResponse = 0;
    sIpcCommand.cmd = DLDI_IPC_CMD_READ_SECTORS;
    sIpcCommand.buffer = buffer;
    sIpcCommand.sector = sector;
    sIpcCommand.count = count;
    DC_InvalidateRange(buffer, 512 * count);
    rtos_clearEvent(&sEvent);
    DC_FlushRange(&sIpcCommand, sizeof(sIpcCommand));
    ipc_sendFifoMessage(IPC_CHANNEL_DLDI, (u32)&sIpcCommand >> 2);
    rtos_waitEvent(&sEvent, false, true);
    return sLastResponse != 0;
}

static bool readSectorsNotCacheAligned(void* buffer, u32 sector, u32 count)
{
    rtos_clearEvent(&sEvent);
    sIpcCommand.cmd = DLDI_IPC_CMD_READ_SECTORS;
    sIpcCommand.count = 1;
    // not cache aligned, use a temp buffer
    DC_InvalidateRange(sTempBuffers[0], 512);
    for (u32 i = 0; i < count; i++)
    {
        sLastResponse = 0;
        sIpcCommand.buffer = sTempBuffers[i & 1];
        sIpcCommand.sector = sector + i;
        DC_FlushRange(&sIpcCommand, sizeof(sIpcCommand));
        ipc_sendFifoMessage(IPC_CHANNEL_DLDI, (u32)&sIpcCommand >> 2);
        if (i != 0)
        {
            memcpy(static_cast<u8*>(buffer) + 512 * (i - 1), sTempBuffers[(i - 1) & 1], 512);
        }
        if (i != count - 1)
        {
            DC_InvalidateRange(sTempBuffers[(i + 1) & 1], 512);
        }
        rtos_waitEvent(&sEvent, false, true);
        if (sLastResponse == 0)
        {
            return false;
        }
    }
    memcpy(static_cast<u8*>(buffer) + 512 * (count - 1), sTempBuffers[(count - 1) & 1], 512);
    return true;
}

extern "C" bool dldi_readSectors(void* buffer, u32 sector, u32 count)
{
    // LOG_TRACE("dldi_readSectors %p, %d, %d\n", buffer, sector, count);
    if (count == 0)
        return true;
    bool ok = false;
    rtos_lockMutex(&sMutex);
    {
        if ((u32)(uintptr_t)buffer & 0x1F)
        {
            LOG_DEBUG("unaligned\n");
            ok = readSectorsNotCacheAligned(buffer, sector, count);
        }
        else
        {
            ok = readSectorsCacheAligned(buffer, sector, count);
        }
    }
    rtos_unlockMutex(&sMutex);
    return ok;
}

static bool writeSectorsCacheAligned(const void* buffer, u32 sector, u32 count)
{
    sLastResponse = 0;
    sIpcCommand.cmd = DLDI_IPC_CMD_WRITE_SECTORS;
    sIpcCommand.buffer = (void*)buffer;
    sIpcCommand.sector = sector;
    sIpcCommand.count = count;
    DC_FlushRange(buffer, 512 * count);
    rtos_clearEvent(&sEvent);
    DC_FlushRange(&sIpcCommand, sizeof(sIpcCommand));
    ipc_sendFifoMessage(IPC_CHANNEL_DLDI, (u32)&sIpcCommand >> 2);
    rtos_waitEvent(&sEvent, false, true);
    return sLastResponse != 0;
}

static bool writeSectorsNotCacheAligned(const void* buffer, u32 sector, u32 count)
{
    rtos_clearEvent(&sEvent);
    sIpcCommand.cmd = DLDI_IPC_CMD_WRITE_SECTORS;
    sIpcCommand.count = 1;
    // not cache aligned, use a temp buffer
    memcpy(sTempBuffers[0], static_cast<const u8*>(buffer), 512);
    DC_FlushRange(sTempBuffers[0], 512);
    for (u32 i = 0; i < count; i++)
    {
        sLastResponse = 0;
        sIpcCommand.buffer = sTempBuffers[i & 1];
        sIpcCommand.sector = sector + i;
        DC_FlushRange(&sIpcCommand, sizeof(sIpcCommand));
        ipc_sendFifoMessage(IPC_CHANNEL_DLDI, (u32)&sIpcCommand >> 2);
        if (i != count - 1)
        {
            memcpy(sTempBuffers[(i + 1) & 1], static_cast<const u8*>(buffer) + 512 * (i + 1), 512);
            DC_FlushRange(sTempBuffers[(i + 1) & 1], 512);
        }
        rtos_waitEvent(&sEvent, false, true);
        if (sLastResponse == 0)
        {
            return false;
        }
    }
    return true;
}

extern "C" bool dldi_writeSectors(const void* buffer, u32 sector, u32 count)
{
    // LOG_TRACE("dldi_writeSectors %p, %d, %d\n", buffer, sector, count);
    if (count == 0)
        return true;
    bool ok = false;
    rtos_lockMutex(&sMutex);
    {
        if ((u32)(uintptr_t)buffer & 0x1F)
        {
            LOG_DEBUG("unaligned\n");
            ok = writeSectorsNotCacheAligned(buffer, sector, count);
        }
        else
        {
            ok = writeSectorsCacheAligned(buffer, sector, count);
        }
    }
    rtos_unlockMutex(&sMutex);
    return ok;
}

extern "C" bool dldi_sync(void)
{
    // NOTE (P0-08): DLDI_IPC_CMD_CLEAR_STATUS only checks isInserted() and clearStatus() on ARM7.
    // Standard DLDI drivers provide no durable media-flush barrier; destructive operations must
    // not rely on dldi_sync() alone as proof of flashcart persistence.
    bool ok = false;
    rtos_lockMutex(&sMutex);
    {
        sLastResponse = 0;
        sIpcCommand.cmd = DLDI_IPC_CMD_CLEAR_STATUS;
        sIpcCommand.buffer = nullptr;
        sIpcCommand.sector = 0;
        sIpcCommand.count = 0;
        rtos_clearEvent(&sEvent);
        DC_FlushRange(&sIpcCommand, sizeof(sIpcCommand));
        ipc_sendFifoMessage(IPC_CHANNEL_DLDI, (u32)&sIpcCommand >> 2);
        rtos_waitEvent(&sEvent, false, true);
        ok = (sLastResponse != 0);
    }
    rtos_unlockMutex(&sMutex);
    return ok;
}