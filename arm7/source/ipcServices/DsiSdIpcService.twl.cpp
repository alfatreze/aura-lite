#include <nds/ndstypes.h>
#include "../mmc/sdmmc.h"
#include "DsiSdIpcService.h"

void DsiSdIpcService::Start()
{
    pico_SDMMC_init(SDMMC_DEV_CARD);
    ThreadIpcService::Start();
}

void DsiSdIpcService::HandleMessage(u32 data)
{
    auto cmd = reinterpret_cast<const dsisd_ipc_cmd_t*>(data << 2);
    switch (cmd->cmd)
    {
        case DSI_SD_IPC_CMD_READ_SECTORS:
            ReadSectors(cmd);
            break;

        case DSI_SD_IPC_CMD_WRITE_SECTORS:
            WriteSectors(cmd);
            break;

        case DSI_SD_IPC_CMD_SYNC:
            Sync(cmd);
            break;

        default:
            SendResponseMessage(SDMMC_ERR_INVAL_PARAM);
            break;
    }
}

void DsiSdIpcService::ReadSectors(const dsisd_ipc_cmd_t* cmd) const
{
    if (cmd->count > 0xFFFFu)
    {
        SendResponseMessage(SDMMC_ERR_INVAL_PARAM);
        return;
    }
    u32 err = pico_SDMMC_readSectors(SDMMC_DEV_CARD, cmd->sector, cmd->buffer, static_cast<u16>(cmd->count));
    SendResponseMessage(err);
}

void DsiSdIpcService::WriteSectors(const dsisd_ipc_cmd_t* cmd) const
{
    if (cmd->count > 0xFFFFu)
    {
        SendResponseMessage(SDMMC_ERR_INVAL_PARAM);
        return;
    }
    u32 err = pico_SDMMC_writeSectors(SDMMC_DEV_CARD, cmd->sector, cmd->buffer, static_cast<u16>(cmd->count));
    SendResponseMessage(err);
}

void DsiSdIpcService::Sync(const dsisd_ipc_cmd_t* cmd) const
{
    (void)cmd;
    SdmmcInfo info{};
    u32 err = pico_SDMMC_getDevInfo(SDMMC_DEV_CARD, &info);
    SendResponseMessage(err);
}
