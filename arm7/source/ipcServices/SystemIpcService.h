#pragma once
#include "ipc/ThreadIpcService.h"
#include "ipcChannels.h"

class SystemIpcService : public ThreadIpcService
{
    u32 _threadStack[128];
    volatile bool _bootSlot2Gba = false;

public:
    SystemIpcService()
        : ThreadIpcService(IPC_CHANNEL_SYSTEM, 10, _threadStack, sizeof(_threadStack)) { }

    void HandleMessage(u32 data) override;
    bool ShouldBootSlot2Gba() const { return _bootSlot2Gba; }
};
