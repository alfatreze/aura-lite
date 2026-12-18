#include "common.h"
#include <string.h>
#include "aura/aura_resolve_save.h"
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "fat/AtomicFatFile.h"
#include "fat/File.h"
#include "fat/ff.h"
#if !defined(__NDS__)
#include "host_fs.h"
#endif
#include "SaveSlotManager.h"

namespace
{
#if !defined(__NDS__)
    bool matchesFaultSubstr(const char* path, const char* substr)
    {
        return path && substr && substr[0] != '\0' && strstr(path, substr) != nullptr;
    }
#endif

    AuraSaveBindResult checkOrBindFatSaveRom(
        const char* saveFsPath,
        const char* rawRomPath,
        bool writeIfMissing)
    {
        if (!saveFsPath || saveFsPath[0] == '\0')
            return AURA_BIND_ERROR;

        char canon[512]{};
        if (!aura_canonicalize_rom_path(rawRomPath, canon, sizeof(canon)))
            return AURA_BIND_ERROR;

        char metaPath[320]{};
        const int mn = mini_snprintf(metaPath, sizeof(metaPath), "%s.meta", saveFsPath);
        if (mn <= 0 || static_cast<size_t>(mn) >= sizeof(metaPath))
            return AURA_BIND_ERROR;

        const AtomicFatFile::FatProbeStatus metaProbe = AtomicFatFile::ProbeFile(metaPath);
        if (metaProbe == AtomicFatFile::FatProbeStatus::Error)
            return AURA_BIND_ERROR;

        if (metaProbe == AtomicFatFile::FatProbeStatus::Regular)
        {
            File f;
            if (f.Open(metaPath, FA_READ | FA_OPEN_EXISTING) != FR_OK)
                return AURA_BIND_ERROR;
            const u32 sz = static_cast<u32>(f.GetSize());
            if (sz == 0 || sz >= 514u)
            {
                f.Close();
                return AURA_BIND_ERROR;
            }
            char stored[514]{};
            u32 bytesRead = 0;
            const bool readOk = (f.Read(stored, sz, bytesRead) == FR_OK && bytesRead == sz);
            if (f.Close() != FR_OK || !readOk)
                return AURA_BIND_ERROR;
            stored[bytesRead] = '\0';
            size_t len = strlen(stored);
            if (len != bytesRead) return AURA_BIND_ERROR;
            while (len > 0 && (stored[len - 1] == '\n' || stored[len - 1] == '\r'))
                stored[--len] = '\0';
            if (stored[0] == '\0')
                return AURA_BIND_ERROR;
            return (strcmp(stored, canon) == 0) ? AURA_BIND_OK_MATCH : AURA_BIND_COLLISION;
        }

        const AtomicFatFile::FatProbeStatus savProbe = AtomicFatFile::ProbeFile(saveFsPath);
        if (savProbe == AtomicFatFile::FatProbeStatus::Error)
            return AURA_BIND_ERROR;
        if (!writeIfMissing)
            return AURA_BIND_OK_NEW;

        char line[514]{};
        const int ln = mini_snprintf(line, sizeof(line), "%s\n", canon);
        if (ln <= 0 || static_cast<size_t>(ln) >= sizeof(line))
            return AURA_BIND_ERROR;

        return AtomicFatFile::WriteValidated(metaPath, line, static_cast<u32>(ln), nullptr, nullptr)
            ? AURA_BIND_OK_NEW
            : AURA_BIND_ERROR;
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

AuraSaveBindResult SaveSlotManager::CheckOrBindSaveRom(
    const char* saveFsPath,
    const char* romPath,
    bool writeIfMissing)
{
    if (!saveFsPath || saveFsPath[0] == '\0' || !romPath || romPath[0] == '\0')
        return AURA_BIND_ERROR;

    if (writeIfMissing)
        AtomicFatFile::EnsureParentDirectories(saveFsPath);

#if !defined(__NDS__)
    char metaPath[320]{};
    const int mn = mini_snprintf(metaPath, sizeof(metaPath), "%s.meta", saveFsPath);
    if (mn <= 0 || static_cast<size_t>(mn) >= sizeof(metaPath))
        return AURA_BIND_ERROR;

    const auto& faults = HostFs::MutableFaults();
    const bool hasHostFault =
        matchesFaultSubstr(saveFsPath, faults.failStatContains) ||
        matchesFaultSubstr(metaPath, faults.failStatContains) ||
        matchesFaultSubstr(metaPath, faults.failReadContains) ||
        matchesFaultSubstr(metaPath, faults.failWriteContains) ||
        matchesFaultSubstr(metaPath, faults.failSyncContains) ||
        matchesFaultSubstr(metaPath, faults.failRenameContains);
    if (!hasHostFault)
    {
        return aura_check_or_bind_ds_save_rom(
            HostFs::ResolvePath(saveFsPath).c_str(),
            romPath,
            writeIfMissing);
    }
#endif
    return checkOrBindFatSaveRom(saveFsPath, romPath, writeIfMissing);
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
        outConflict.ioError = true;
        outConflict.needsReview = true;
        return true;
    }

    const AtomicFatFile::FatProbeStatus canonProbe = AtomicFatFile::ProbeFile(outConflict.canonicalPath);
    if (canonProbe == AtomicFatFile::FatProbeStatus::Error)
    {
        outConflict.ioError = true;
        outConflict.needsReview = true;
        return true;
    }
    outConflict.canonicalExists = (canonProbe == AtomicFatFile::FatProbeStatus::Regular);

    if (outConflict.canonicalExists)
    {
        const AuraSaveBindResult bindRes = CheckOrBindSaveRom(outConflict.canonicalPath, romPath, false);
        if (bindRes == AURA_BIND_COLLISION)
            outConflict.fnvCollision = true;
        else if (bindRes == AURA_BIND_ERROR)
            outConflict.ioError = true;
    }

    char rawAliases[LegacySaveConflict::kMaxLegacyAliases][AURA_MAX_SAVE_PATH]{};
    size_t aliasCount = 0;
    if (aura_enumerate_legacy_crc8_saves(
            uid8, gameCode4, romPath,
            rawAliases, LegacySaveConflict::kMaxLegacyAliases, &aliasCount))
    {
        for (size_t i = 0; i < aliasCount; ++i)
        {
            char candidate[AURA_MAX_SAVE_PATH]{};
            StringUtil::Copy(candidate, rawAliases[i], sizeof(candidate));
            if (saveSlot > 0 && saveSlot <= 3)
            {
                const size_t len = strlen(candidate);
                if (len + 2 <= sizeof(candidate))
                {
                    candidate[len] = static_cast<char>('0' + saveSlot);
                    candidate[len + 1] = '\0';
                }
                else
                {
                    continue;
                }
            }

            const AtomicFatFile::FatProbeStatus p = AtomicFatFile::ProbeFile(candidate);
            if (p == AtomicFatFile::FatProbeStatus::Error)
            {
                outConflict.ioError = true;
                continue;
            }
            if (p == AtomicFatFile::FatProbeStatus::Regular)
            {
                if (outConflict.legacyMatchCount < LegacySaveConflict::kMaxLegacyAliases)
                {
                    StringUtil::Copy(
                        outConflict.legacyCrc8Paths[outConflict.legacyMatchCount],
                        candidate,
                        sizeof(outConflict.legacyCrc8Paths[0]));
                    ++outConflict.legacyMatchCount;
                }
                if (outConflict.legacyCrc8Path[0] == '\0')
                {
                    StringUtil::Copy(outConflict.legacyCrc8Path, candidate, sizeof(outConflict.legacyCrc8Path));
                }
                outConflict.legacyCrc8Exists = true;
            }
        }
    }

    outConflict.needsReview = outConflict.ioError || outConflict.fnvCollision ||
        (outConflict.legacyCrc8Exists && !outConflict.canonicalExists);
    return outConflict.needsReview;
}

bool SaveSlotManager::MigrateLegacyCrc8Save(
    const char* legacyPath,
    const char* canonicalPath,
    const char* romPath)
{
    if (!legacyPath || legacyPath[0] == '\0' ||
        !canonicalPath || canonicalPath[0] == '\0' ||
        !romPath || romPath[0] == '\0')
    {
        return false;
    }

    if (AtomicFatFile::ProbeFile(legacyPath) != AtomicFatFile::FatProbeStatus::Regular)
        return false;

    const AtomicFatFile::FatProbeStatus dstProbe = AtomicFatFile::ProbeFile(canonicalPath);
    if (dstProbe != AtomicFatFile::FatProbeStatus::Absent)
        return false;

    const AuraSaveBindResult preCheck = CheckOrBindSaveRom(canonicalPath, romPath, false);
    if (preCheck == AURA_BIND_COLLISION || preCheck == AURA_BIND_ERROR)
        return false;

    if (!AtomicFatFile::CopyAndVerify(legacyPath, canonicalPath))
        return false;

    const AuraSaveBindResult bindRes = CheckOrBindSaveRom(canonicalPath, romPath, true);
    return bindRes == AURA_BIND_OK_NEW || bindRes == AURA_BIND_OK_MATCH;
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
    (void)fileName;
    if (!outStatus || maxLen == 0)
        return false;
    if (!romPath || romPath[0] == '\0')
    {
        StringUtil::Copy(outStatus, "Invalid ROM path", maxLen);
        return false;
    }

    if (saveSlot > 3)
    {
        StringUtil::Copy(outStatus, "Invalid save slot", maxLen);
        return false;
    }

    char canonRom[AURA_MAX_SAVE_PATH]{};
    if (!aura_canonicalize_rom_path(romPath, canonRom, sizeof(canonRom)))
    {
        StringUtil::Copy(outStatus, "ROM path too long", maxLen);
        return false;
    }

    char srcSavePath[AURA_MAX_SAVE_PATH]{};
    if (!BuildSavePathForRom(isOwner, uid8, gameCode4, canonRom, saveSlot, srcSavePath, sizeof(srcSavePath)))
    {
        StringUtil::Copy(outStatus, "Invalid save path", maxLen);
        return false;
    }

    const AtomicFatFile::FatProbeStatus srcProbe = AtomicFatFile::ProbeFile(srcSavePath);
    if (srcProbe == AtomicFatFile::FatProbeStatus::Error)
    {
        StringUtil::Copy(outStatus, "Save read error", maxLen);
        return false;
    }

    // A matching hash is insufficient when two ROM paths share a save ID.
    if (!isOwner && srcProbe == AtomicFatFile::FatProbeStatus::Regular)
    {
        const auto binding = CheckOrBindSaveRom(srcSavePath, canonRom, false);
        if (binding == AURA_BIND_COLLISION || binding == AURA_BIND_ERROR)
        {
            StringUtil::Copy(outStatus, binding == AURA_BIND_COLLISION
                ? "Save belongs to another ROM" : "Cannot verify save", maxLen);
            return false;
        }
    }

    u32 srcSize = 0;
    u64 srcHash = 0;
    if (srcProbe != AtomicFatFile::FatProbeStatus::Regular ||
        !AtomicFatFile::ComputeFileSizeAndFnv1a64(srcSavePath, srcSize, srcHash))
    {
        StringUtil::Copy(outStatus, "No .sav found", maxLen);
        return false;
    }

    char cleanUid[9]{};
    if (isOwner && (!uid8 || uid8[0] == '\0'))
        StringUtil::Copy(cleanUid, "owner001", sizeof(cleanUid));
    else
        aura_sanitize_uid8(uid8, cleanUid);

    char cleanCode[5]{};
    aura_sanitize_gamecode4(gameCode4, cleanCode);
    const uint32_t hash32 = aura_fnv32_path(canonRom);

    // P0-11: Partition both owner and secondary backups by profile UID + canonical ROM FNV-32 + slot,
    // bind canonical ROM identity via .meta, and retain monotonic .prev_<n>.sav generations.
    char dstPath[AURA_MAX_SAVE_PATH]{};
    const char* rootPrefix = isOwner ? "/_pico/backups" : "/_aura/p";
    const char* midSegment = isOwner ? "" : "/backups";
    int dstLen = 0;
    if (saveSlot > 0 && saveSlot <= 3)
    {
        dstLen = mini_snprintf(
            dstPath, sizeof(dstPath),
            "%s/%s%s/%s_%08x_s%u.sav",
            rootPrefix, cleanUid, midSegment, cleanCode,
            static_cast<unsigned>(hash32), static_cast<unsigned>(saveSlot));
    }
    else
    {
        dstLen = mini_snprintf(
            dstPath, sizeof(dstPath),
            "%s/%s%s/%s_%08x.sav",
            rootPrefix, cleanUid, midSegment, cleanCode,
            static_cast<unsigned>(hash32));
    }

    if (dstLen <= 0 || dstLen >= static_cast<int>(sizeof(dstPath)))
    {
        StringUtil::Copy(outStatus, "Backup path err", maxLen);
        return false;
    }

    AtomicFatFile::EnsureParentDirectories(dstPath);

    const AuraSaveBindResult metaBind = CheckOrBindSaveRom(dstPath, canonRom, true);
    if (metaBind == AURA_BIND_COLLISION)
    {
        StringUtil::Copy(outStatus, "Backup ID conflict", maxLen);
        return false;
    }
    if (metaBind == AURA_BIND_ERROR)
    {
        StringUtil::Copy(outStatus, "Backup meta err", maxLen);
        return false;
    }

    const AtomicFatFile::FatProbeStatus dstProbe = AtomicFatFile::ProbeFile(dstPath);
    if (dstProbe == AtomicFatFile::FatProbeStatus::Error)
    {
        StringUtil::Copy(outStatus, "Backup stat err", maxLen);
        return false;
    }

    if (dstProbe == AtomicFatFile::FatProbeStatus::Regular)
    {
        u32 dstSize = 0;
        u64 dstHash = 0;
        const bool dstOk = AtomicFatFile::ComputeFileSizeAndFnv1a64(dstPath, dstSize, dstHash);
        if (!dstOk || dstSize != srcSize || dstHash != srcHash)
        {
            char prevPath[304]{};
            if (AtomicFatFile::AllocateNextPrevGenerationPath(dstPath, prevPath, sizeof(prevPath)) !=
                    AtomicFatFile::PrevGenAllocStatus::Allocated ||
                !AtomicFatFile::CopyAndVerify(dstPath, prevPath))
            {
                StringUtil::Copy(outStatus, "Backup prev err", maxLen);
                return false;
            }
            const AuraSaveBindResult prevBind = CheckOrBindSaveRom(prevPath, canonRom, true);
            if (prevBind == AURA_BIND_COLLISION || prevBind == AURA_BIND_ERROR)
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
