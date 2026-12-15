#pragma once
#include <nds/ndstypes.h>
#include <stddef.h>

struct LegacySaveConflict
{
    bool canonicalExists = false;
    bool legacyCrc8Exists = false;
    bool needsReview = false;
    char canonicalPath[256]{};
    char legacyCrc8Path[256]{};
};

/// @brief Handles profile-aware multi-slot save path resolution, legacy CRC-8 conflict discovery,
///        and crash-safe backups.
class SaveSlotManager
{
public:
    static bool BuildSavePathForRom(
        bool isOwner,
        const char* uid8,
        const char* gameCode4,
        const char* romPath,
        u8 saveSlot,
        char* outPath,
        u32 maxLen);

    static bool DiscoverLegacyCrc8Save(
        bool isOwner,
        const char* uid8,
        const char* gameCode4,
        const char* romPath,
        u8 saveSlot,
        LegacySaveConflict& outConflict);

    static bool BackupSave(
        bool isOwner,
        const char* uid8,
        const char* gameCode4,
        const char* romPath,
        const char* fileName,
        u8 saveSlot,
        char* outStatus,
        u32 maxLen);
};
