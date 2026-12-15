#include "common.h"
#include <string.h>
#include "aura/aura_resolve_save.h"
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "fat/AtomicFatFile.h"
#include "fat/ff.h"
#include "SaveSlotManager.h"

namespace
{
    void extractStem(const char* fileNameOrPath, char* outStem, u32 maxLen)
    {
        if (!fileNameOrPath || !outStem || maxLen == 0)
            return;
        const char* slash = strrchr(fileNameOrPath, '/');
        const char* base = slash ? (slash + 1) : fileNameOrPath;
        StringUtil::Copy(outStem, base, maxLen);
        char* dot = strrchr(outStem, '.');
        if (dot && dot > outStem)
            *dot = 0;
    }

    bool isRegularFile(const char* path)
    {
        if (!path || path[0] == '\0')
            return false;
        FILINFO st{};
        return f_stat(path, &st) == FR_OK && (st.fattrib & AM_DIR) == 0;
    }
}

bool SaveSlotManager::BuildSavePathForRom(
    bool isOwner,
    const char* uid8,
    const char* gameCode4,
    const char* romPath,
    u8 saveSlot,
    char* outPath,
    u32 maxLen)
{
    if (!romPath || !outPath || maxLen == 0)
        return false;
    return aura_resolve_ds_slot_save_path(isOwner, uid8, gameCode4, romPath, saveSlot, outPath, maxLen);
}

bool SaveSlotManager::DiscoverLegacyCrc8Save(
    bool isOwner,
    const char* uid8,
    const char* gameCode4,
    const char* romPath,
    u8 saveSlot,
    LegacySaveConflict& outConflict)
{
    outConflict = LegacySaveConflict{};
    if (isOwner || !romPath || romPath[0] == '\0')
        return false;

    if (!aura_resolve_ds_slot_save_path(
            false, uid8, gameCode4, romPath, saveSlot,
            outConflict.canonicalPath, sizeof(outConflict.canonicalPath)))
    {
        return false;
    }

    if (!aura_resolve_legacy_crc8_save(
            uid8, gameCode4, romPath,
            outConflict.legacyCrc8Path, sizeof(outConflict.legacyCrc8Path)))
    {
        return false;
    }

    if (saveSlot > 0 && saveSlot <= 3)
    {
        const size_t len = strlen(outConflict.legacyCrc8Path);
        if (len + 2 <= sizeof(outConflict.legacyCrc8Path))
        {
            outConflict.legacyCrc8Path[len] = static_cast<char>('0' + saveSlot);
            outConflict.legacyCrc8Path[len + 1] = '\0';
        }
    }

    outConflict.canonicalExists = isRegularFile(outConflict.canonicalPath);
    outConflict.legacyCrc8Exists = isRegularFile(outConflict.legacyCrc8Path);
    outConflict.needsReview = outConflict.legacyCrc8Exists && !outConflict.canonicalExists;
    return outConflict.needsReview;
}

bool SaveSlotManager::BackupSave(
    bool isOwner,
    const char* uid8,
    const char* gameCode4,
    const char* romPath,
    const char* fileName,
    u8 saveSlot,
    char* outStatus,
    u32 maxLen)
{
    if (!outStatus || maxLen == 0)
        return false;
    if (!romPath || romPath[0] == '\0')
    {
        StringUtil::Copy(outStatus, "Invalid ROM path", maxLen);
        return false;
    }

    char srcSavePath[256]{};
    if (!BuildSavePathForRom(isOwner, uid8, gameCode4, romPath, saveSlot, srcSavePath, sizeof(srcSavePath)))
    {
        StringUtil::Copy(outStatus, "Invalid save path", maxLen);
        return false;
    }

    u32 srcSize = 0;
    u64 srcHash = 0;
    if (!isRegularFile(srcSavePath) || !AtomicFatFile::ComputeFileSizeAndFnv1a64(srcSavePath, srcSize, srcHash))
    {
        StringUtil::Copy(outStatus, "No .sav found", maxLen);
        return false;
    }

    char dstPath[256]{};
    int dstLen = 0;
    if (isOwner)
    {
        char stem[160]{};
        extractStem((fileName && fileName[0] != '\0') ? fileName : romPath, stem, sizeof(stem));
        if (saveSlot > 0 && saveSlot <= 3)
            dstLen = mini_snprintf(dstPath, sizeof(dstPath), "/_pico/backups/%s_s%u.sav", stem, static_cast<unsigned>(saveSlot));
        else
            dstLen = mini_snprintf(dstPath, sizeof(dstPath), "/_pico/backups/%s.sav", stem);
    }
    else
    {
        char cleanUid[9]{};
        aura_sanitize_uid8(uid8, cleanUid);
        char cleanCode[5]{};
        aura_sanitize_gamecode4(gameCode4, cleanCode);
        const uint32_t hash32 = aura_fnv32_path(romPath);
        if (saveSlot > 0 && saveSlot <= 3)
        {
            dstLen = mini_snprintf(
                dstPath, sizeof(dstPath),
                "/_aura/p/%s/backups/%s_%08x_s%u.sav",
                cleanUid, cleanCode, static_cast<unsigned>(hash32), static_cast<unsigned>(saveSlot));
        }
        else
        {
            dstLen = mini_snprintf(
                dstPath, sizeof(dstPath),
                "/_aura/p/%s/backups/%s_%08x.sav",
                cleanUid, cleanCode, static_cast<unsigned>(hash32));
        }
    }

    if (dstLen <= 0 || dstLen >= static_cast<int>(sizeof(dstPath)))
    {
        StringUtil::Copy(outStatus, "Backup path err", maxLen);
        return false;
    }

    AtomicFatFile::EnsureParentDirectories(dstPath);

    if (isRegularFile(dstPath))
    {
        u32 dstSize = 0;
        u64 dstHash = 0;
        const bool dstOk = AtomicFatFile::ComputeFileSizeAndFnv1a64(dstPath, dstSize, dstHash);
        if (!dstOk || dstSize != srcSize || dstHash != srcHash)
        {
            char prevPath[280]{};
            const int prevLen = mini_snprintf(prevPath, sizeof(prevPath), "%s.prev.sav", dstPath);
            if (prevLen <= 0 || prevLen >= static_cast<int>(sizeof(prevPath)) ||
                !AtomicFatFile::CopyAndVerify(dstPath, prevPath))
            {
                StringUtil::Copy(outStatus, "Backup prev err", maxLen);
                return false;
            }
        }
        else
        {
            StringUtil::Copy(outStatus, "Backup saved!", maxLen);
            return true;
        }
    }

    if (!AtomicFatFile::CopyAndVerify(srcSavePath, dstPath))
    {
        StringUtil::Copy(outStatus, "Backup failed", maxLen);
        return false;
    }

    StringUtil::Copy(outStatus, "Backup saved!", maxLen);
    return true;
}
