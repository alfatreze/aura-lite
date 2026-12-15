#pragma once
#include <nds/ndstypes.h>
#include <stddef.h>
#include "aura/aura_resolve_save.h"

struct LegacySaveConflict
{
    static constexpr size_t kMaxLegacyAliases = 4;

    bool canonicalExists = false;
    bool legacyCrc8Exists = false;
    bool needsReview = false;
    bool ioError = false;
    bool fnvCollision = false;
    size_t legacyMatchCount = 0;
    char canonicalPath[AURA_MAX_SAVE_PATH]{};
    char legacyCrc8Path[AURA_MAX_SAVE_PATH]{};
    char legacyCrc8Paths[kMaxLegacyAliases][AURA_MAX_SAVE_PATH]{};
};

/// @brief Handles profile-aware multi-slot save path resolution, legacy CRC-8 conflict discovery,
///        FNV-32 collision checking via .meta sidecars, and crash-safe backups.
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

    static AuraSaveBindResult CheckOrBindSaveRom(
        const char* saveFsPath,
        const char* romPath,
        bool writeIfMissing);

    static bool MigrateLegacyCrc8Save(
        const char* legacyPath,
        const char* canonicalPath,
        const char* romPath);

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
