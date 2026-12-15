#pragma once
#include <nds/ndstypes.h>

/// @brief Handles multi-slot save path resolution and one-tap backups to /_pico/backups.
class SaveSlotManager
{
public:
    static void BuildSavePathForRom(const char* romPath, u8 saveSlot, char* outPath, u32 maxLen);
    static bool BackupSave(const char* romPath, const char* fileName, u8 saveSlot,
        char* outStatus, u32 maxLen);
};
