#pragma once

#include "fat/AtomicFatFile.h"
#include "fat/ff.h"

namespace LumenLaunch
{
    inline const char* ResolvePath()
    {
        FILINFO info{};
        if (f_stat("/_switcher/config.json", &info) != FR_OK || (info.fattrib & AM_DIR) || !info.fsize)
            return nullptr;

        // Only fall back when a candidate is absent. An I/O error is not
        // evidence that the next shell in the search order belongs to Lumen.
        constexpr const char* entries[] = {"/LUMEN_SWITCHER.nds", "/_picoboot.nds", "/boot.nds"};
        for (const auto* path : entries)
        {
            const FRESULT result = f_stat(path, &info);
            if (result == FR_OK)
                return (info.fattrib & AM_DIR) || !info.fsize ? nullptr : path;
            if (result != FR_NO_FILE && result != FR_NO_PATH)
                return nullptr;
        }
        return nullptr;
    }

    inline bool RequestPicker()
    {
        return AtomicFatFile::WriteValidated("/_switcher/force_menu", "1", 1);
    }
}
