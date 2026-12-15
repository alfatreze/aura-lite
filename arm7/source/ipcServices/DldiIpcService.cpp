#include "common.h"
#include <string.h>
#include <nds/disc_io.h>
#include "aura/pico_loader_header.h"
#include "DldiIpcService.h"

namespace
{
    constexpr size_t kArm7DldiIwramCapacity = 16u * 1024u;
}

extern FN_MEDIUM_STARTUP _DLDI_startup_ptr;
extern FN_MEDIUM_ISINSERTED _DLDI_isInserted_ptr;
extern FN_MEDIUM_READSECTORS _DLDI_readSectors_ptr;
extern FN_MEDIUM_WRITESECTORS _DLDI_writeSectors_ptr;
extern FN_MEDIUM_CLEARSTATUS _DLDI_clearStatus_ptr;

void DldiIpcService::HandleMessage(u32 data)
{
    auto cmd = reinterpret_cast<const dldi_ipc_cmd_t*>(data << 2);
    switch (cmd->cmd)
    {
        case DLDI_IPC_CMD_SETUP:
            SetupDldi(cmd);
            break;

        case DLDI_IPC_CMD_READ_SECTORS:
            ReadSectors(cmd);
            break;

        case DLDI_IPC_CMD_WRITE_SECTORS:
            WriteSectors(cmd);
            break;

        case DLDI_IPC_CMD_CLEAR_STATUS:
            ClearStatus(cmd);
            break;

        default:
            SendResponseMessage(0u);
            break;
    }
}

void DldiIpcService::SetupDldi(const dldi_ipc_cmd_t* cmd) const
{
    if (!cmd || !cmd->buffer)
    {
        SendResponseMessage(0u);
        return;
    }

    const uint8_t* driver = static_cast<const uint8_t*>(cmd->buffer);
    size_t copyBytes = 0;
    if (!pload_validate_dldi_bounds(driver, kArm7DldiIwramCapacity, kArm7DldiIwramCapacity, &copyBytes) ||
        cmd->count == 0u ||
        cmd->count > kArm7DldiIwramCapacity ||
        cmd->count != copyBytes)
    {
        SendResponseMessage(0u);
        return;
    }

    memcpy((void*)0x037F8000, driver, copyBytes);
    if (copyBytes < kArm7DldiIwramCapacity)
    {
        memset(reinterpret_cast<uint8_t*>(0x037F8000) + copyBytes, 0, kArm7DldiIwramCapacity - copyBytes);
    }

    bool result = _DLDI_startup_ptr();
    SendResponseMessage(result ? 1u : 0u);
}

void DldiIpcService::ReadSectors(const dldi_ipc_cmd_t* cmd) const
{
    bool ok = _DLDI_readSectors_ptr(cmd->sector, cmd->count, cmd->buffer);
    SendResponseMessage(ok ? 1u : 0u);
}

void DldiIpcService::WriteSectors(const dldi_ipc_cmd_t* cmd) const
{
    bool ok = _DLDI_writeSectors_ptr(cmd->sector, cmd->count, cmd->buffer);
    SendResponseMessage(ok ? 1u : 0u);
}

void DldiIpcService::ClearStatus(const dldi_ipc_cmd_t* cmd) const
{
    (void)cmd;
    // NOTE (P0-08): The DS DLDI DISC_INTERFACE ABI only provides isInserted() and clearStatus().
    // Unlike DSi SD (CMD13 / TMIO_cardDetected), DLDI has NO hardware cache-flush or card-busy
    // synchronization primitive, so clearStatus() cannot prove durable media commit on flashcarts.
    // Callers performing destructive moves over DLDI must treat durability as unproven.
    bool ok = (_DLDI_isInserted_ptr != nullptr && _DLDI_isInserted_ptr()) &&
              (_DLDI_clearStatus_ptr != nullptr && _DLDI_clearStatus_ptr());
    SendResponseMessage(ok ? 1u : 0u);
}
