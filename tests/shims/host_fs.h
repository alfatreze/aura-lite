#pragma once
#include <nds/ndstypes.h>
#include "fat/ff.h"
#include <string>

namespace HostFs
{
    struct FaultConfig
    {
        const char* failWriteContains = nullptr;
        const char* failReadContains = nullptr;
        const char* failSyncContains = nullptr;
        const char* failUnlinkContains = nullptr;
        const char* failRenameContains = nullptr;
        const char* failStatContains = nullptr;
        const char* corruptReadExactPath = nullptr;
        int failStatRemaining = -1;
        int failReadRemaining = -1;
        bool unprovenMediaDurability = false;
        FRESULT writeError = FR_DISK_ERR;
        FRESULT readError = FR_DISK_ERR;
        FRESULT syncError = FR_DISK_ERR;
        FRESULT unlinkError = FR_DENIED;
        FRESULT renameError = FR_DISK_ERR;
        FRESULT statError = FR_DISK_ERR;
    };

    void SetRoot(const std::string& rootPath);
    const std::string& GetRoot();
    std::string ResolvePath(const char* dsPath);
    const std::string& GetCwd();
    void SetCwd(const std::string& dsPath);

    void ResetFaults();
    FaultConfig& MutableFaults();
}
