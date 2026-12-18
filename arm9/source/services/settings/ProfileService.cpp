#include "common.h"
#include "ProfileService.h"
#include "romBrowser/SaveSlotManager.h"

#include "aura/aura_resolve_save.h"
#pragma push_macro("snprintf")
#undef snprintf
#include "aura/profile_state_format.hpp"
#pragma pop_macro("snprintf")
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "fat/AtomicFatFile.h"
#include "fat/File.h"
#include "fat/ff.h"
#if defined(__NDS__)
#include "fat/diskio.h"
#else
#include "host_fs.h"
#endif

#include <algorithm>
#include <cctype>
#include <memory>
#include <string.h>
#include <strings.h>

namespace
{
    constexpr u32 kMaxProfileJsonBytes = 32u * 1024u;
    MoveSaveOutcome sLastMoveResult = MoveSaveOutcome::Failed;

    bool readFatFileString(const char* path, std::string& out)
    {
        out.clear();
        File f;
        if (f.Open(path, FA_READ | FA_OPEN_EXISTING) != FR_OK)
            return false;

        u32 sz = f.GetSize();
        if (sz == 0 || sz > kMaxProfileJsonBytes)
            return false;

        out.resize(sz);
        u32 bytesRead = 0;
        if (f.Read(out.data(), sz, bytesRead) != FR_OK || bytesRead != sz)
        {
            out.clear();
            return false;
        }
        return f.Close() == FR_OK;
    }

    bool validateManifestFile(const char* path, void*)
    {
        std::string raw;
        if (!readFatFileString(path, raw))
            return false;
        aura::ProfilesManifest parsed;
        return aura::ParseProfilesManifestJson(raw, parsed);
    }

    bool validateProfileFile(const char* path, void*)
    {
        std::string raw;
        if (!readFatFileString(path, raw))
            return false;
        aura::UserProfile parsed;
        return aura::ParseProfileJson(raw, parsed);
    }

    bool validateFavoritesFile(const char* path, void*)
    {
        std::string raw;
        if (!readFatFileString(path, raw))
            return false;
        std::vector<std::string> parsedKeys;
        return aura::ParseProfileFavoritesJson(raw, parsedKeys);
    }

    u32 readLe32(const u8* p)
    {
        return static_cast<u32>(p[0])
            | (static_cast<u32>(p[1]) << 8)
            | (static_cast<u32>(p[2]) << 16)
            | (static_cast<u32>(p[3]) << 24);
    }

    bool endsWithNoCase(const char* s, const char* suffix)
    {
        if (!s || !suffix)
            return false;
        size_t slen = strlen(s);
        size_t xlen = strlen(suffix);
        if (slen < xlen)
            return false;
        return strcasecmp(s + (slen - xlen), suffix) == 0;
    }

    bool isAsciiAlnum(char c)
    {
        unsigned char uc = static_cast<unsigned char>(c);
        return (uc >= '0' && uc <= '9')
            || (uc >= 'A' && uc <= 'Z')
            || (uc >= 'a' && uc <= 'z');
    }

    void setFallbackOwnerManifest(aura::ProfilesManifest& manifest)
    {
        manifest = aura::ProfilesManifest{};
        manifest.schemaVersion = aura::ProfilesManifest::kSchemaVersion;
        manifest.profiles.push_back(aura::DefaultOwnerProfile());
        manifest.activeUid = manifest.profiles[0].uid8;
    }

    bool hasProvenMediaDurability()
    {
#if defined(__NDS__)
        // P0-08: DSi SD (pdrv == 1 / DEV_SD) verifies card detection and CMD13 status via CTRL_SYNC.
        // DLDI (pdrv == 0 / DEV_FAT) lacks any hardware cache-flush / card-busy barrier in DISC_INTERFACE,
        // so durability cannot be proven; refuse destructive source unlink on DLDI.
        extern FATFS gFatFs;
        if (gFatFs.fs_type == 0)
            return false;
        if (gFatFs.pdrv == 0)
            return false;
        return disk_ioctl(gFatFs.pdrv, CTRL_SYNC, nullptr) == RES_OK;
#else
        return !HostFs::MutableFaults().unprovenMediaDurability;
#endif
    }
}  // namespace

ProfileService::ProfileService()
{
    rtos_createMutex(&_mutex);
    EnsureValidManifest();
}

void ProfileService::EnsureValidManifest()
{
    if (_manifest.profiles.empty())
    {
        setFallbackOwnerManifest(_manifest);
        return;
    }

    for (auto& p : _manifest.profiles)
    {
        aura::ClampUserProfile(p);
    }

    if (FindProfile(_manifest.activeUid) == nullptr)
    {
        _manifest.activeUid = _manifest.profiles[0].uid8;
    }
}

bool ProfileService::Load()
{
    rtos_lockMutex(&_mutex);
    _autoSeeded = false;
    _manifestCorrupt = false;
    _manifestLoadStatus = aura::ManifestLoadStatus::Missing;

    const char* manifestPath = aura::ProfilePaths::ManifestPath();
    const bool recovered = AtomicFatFile::RecoverValidated(manifestPath, validateManifestFile, nullptr);

    if (!recovered)
    {
        const std::string bakPath = std::string(manifestPath) + ".bak";
        const std::string partPath = std::string(manifestPath) + ".part";
        FILINFO st{};
        const FRESULT frMain = f_stat(manifestPath, &st);
        const FRESULT frBak = f_stat(bakPath.c_str(), &st);
        const FRESULT frPart = f_stat(partPath.c_str(), &st);
        const bool cleanMissing =
            (frMain == FR_NO_FILE || frMain == FR_NO_PATH) &&
            (frBak == FR_NO_FILE || frBak == FR_NO_PATH) &&
            (frPart == FR_NO_FILE || frPart == FR_NO_PATH);

        if (cleanMissing)
        {
            setFallbackOwnerManifest(_manifest);
            _autoSeeded = true;
            _manifestCorrupt = false;
            _manifestLoadStatus = aura::ManifestLoadStatus::Missing;
            rtos_unlockMutex(&_mutex);
            return Save();
        }

        // Recovery blocked or manifest/sidecars corrupt or unreadable:
        // hold safe in-memory fallback (owner001) without overwriting disk files.
        setFallbackOwnerManifest(_manifest);
        _manifestCorrupt = true;
        _manifestLoadStatus = aura::ManifestLoadStatus::CorruptOrUnsupported;
        rtos_unlockMutex(&_mutex);
        return false;
    }

    std::string rawJson;
    if (!readFatFileString(manifestPath, rawJson))
    {
        setFallbackOwnerManifest(_manifest);
        _manifestCorrupt = true;
        _manifestLoadStatus = aura::ManifestLoadStatus::CorruptOrUnsupported;
        rtos_unlockMutex(&_mutex);
        return false;
    }

    aura::ProfilesManifest parsed;
    if (!aura::ParseProfilesManifestJson(rawJson, parsed))
    {
        setFallbackOwnerManifest(_manifest);
        _manifestCorrupt = true;
        _manifestLoadStatus = aura::ManifestLoadStatus::CorruptOrUnsupported;
        rtos_unlockMutex(&_mutex);
        return false;
    }

    for (auto& p : parsed.profiles)
    {
        std::string pPath = aura::ProfilePaths::ProfileJsonPath(p.uid8);
        AtomicFatFile::RecoverValidated(pPath.c_str(), validateProfileFile, nullptr);
    }

    _manifest = std::move(parsed);
    EnsureValidManifest();
    _manifestCorrupt = false;
    _manifestLoadStatus = aura::ManifestLoadStatus::Loaded;
    rtos_unlockMutex(&_mutex);
    return true;
}

bool ProfileService::Save() const
{
    rtos_lockMutex(&_mutex);
    if (_manifestCorrupt)
    {
        rtos_unlockMutex(&_mutex);
        return false;
    }

    aura::ProfilesManifest snapshot = _manifest;
    if (snapshot.profiles.empty())
    {
        snapshot.profiles.push_back(aura::DefaultOwnerProfile());
        snapshot.activeUid = snapshot.profiles[0].uid8;
    }

    // Profiles.json is the commit point. If a mirror write fails, a switch or
    // creation must still be rolled back on disk as well as in memory.
    for (const auto& p : snapshot.profiles)
    {
        const std::string pPath = aura::ProfilePaths::ProfileJsonPath(p.uid8);
        const std::string pJson = aura::SerializeProfileJson(p);
        if (!AtomicFatFile::WriteValidated(
                pPath.c_str(),
                pJson.data(),
                static_cast<u32>(pJson.size()),
                validateProfileFile,
                nullptr))
        {
            rtos_unlockMutex(&_mutex);
            return false;
        }
    }

    const std::string manifestJson = aura::SerializeProfilesManifestJson(snapshot);
    if (!AtomicFatFile::WriteValidated(
            aura::ProfilePaths::ManifestPath(),
            manifestJson.data(),
            static_cast<u32>(manifestJson.size()),
            validateManifestFile,
            nullptr))
    {
        rtos_unlockMutex(&_mutex);
        return false;
    }

    rtos_unlockMutex(&_mutex);
    return true;
}

bool ProfileService::ResetCorruptManifestToDefault()
{
    rtos_lockMutex(&_mutex);
    if (!_manifestCorrupt)
    {
        rtos_unlockMutex(&_mutex);
        return false;
    }
    setFallbackOwnerManifest(_manifest);
    _autoSeeded = true;
    _manifestCorrupt = false;
    _manifestLoadStatus = aura::ManifestLoadStatus::Loaded;
    rtos_unlockMutex(&_mutex);
    if (Save())
        return true;
    rtos_lockMutex(&_mutex);
    _manifestCorrupt = true;
    _autoSeeded = false;
    _manifestLoadStatus = aura::ManifestLoadStatus::CorruptOrUnsupported;
    rtos_unlockMutex(&_mutex);
    return false;
}

const aura::UserProfile& ProfileService::GetActiveProfile() const
{
    for (const auto& p : _manifest.profiles)
    {
        if (p.uid8 == _manifest.activeUid)
            return p;
    }
    return _manifest.profiles[0];
}

aura::UserProfile& ProfileService::GetMutableActiveProfile()
{
    EnsureValidManifest();
    for (auto& p : _manifest.profiles)
    {
        if (p.uid8 == _manifest.activeUid)
            return p;
    }
    return _manifest.profiles[0];
}

const aura::UserProfile* ProfileService::FindProfile(std::string_view uid8) const
{
    if (!aura::IsStrictUid8Token(uid8))
        return nullptr;
    std::string clean = aura::SanitizeProfileUid8(uid8);
    for (const auto& p : _manifest.profiles)
    {
        if (p.uid8 == uid8 || p.uid8 == clean)
            return &p;
    }
    return nullptr;
}

aura::UserProfile* ProfileService::FindMutableProfile(std::string_view uid8)
{
    return const_cast<aura::UserProfile*>(
        const_cast<const ProfileService*>(this)->FindProfile(uid8));
}

const aura::UserProfile* ProfileService::PeekNextProfile() const
{
    if (_manifest.profiles.size() <= 1)
        return nullptr;

    size_t curIdx = 0;
    for (size_t i = 0; i < _manifest.profiles.size(); ++i)
    {
        if (_manifest.profiles[i].uid8 == _manifest.activeUid)
        {
            curIdx = i;
            break;
        }
    }
    size_t nextIdx = (curIdx + 1) % _manifest.profiles.size();
    return &_manifest.profiles[nextIdx];
}

bool ProfileService::CycleActiveProfile(std::string_view pinAttempt)
{
    const aura::UserProfile* next = PeekNextProfile();
    if (!next)
        return false;
    return SwitchProfile(next->uid8, pinAttempt);
}

bool ProfileService::SwitchProfile(std::string_view uid8, std::string_view pinAttempt)
{
    if (_manifestCorrupt)
        return false;

    const aura::UserProfile* target = FindProfile(uid8);
    if (!target)
        return false;

    if (!aura::VerifyKidLockPin(*target, pinAttempt))
        return false;

    std::string prevUid = _manifest.activeUid;
    _manifest.activeUid = target->uid8;
    if (!Save())
    {
        _manifest.activeUid = std::move(prevUid);
        return false;
    }
    return true;
}

bool ProfileService::CreateProfile(
    std::string_view name,
    uint8_t avatarId,
    std::string_view pinCombo,
    aura::UserProfile* outCreated)
{
    if (_manifestCorrupt)
        return false;
    if (_manifest.profiles.size() >= 8)
        return false;
    if (!aura::IsValidKidLockPin(pinCombo))
        return false;

    std::string uid8;
    const uint32_t baseSalt = static_cast<uint32_t>(_manifest.profiles.size());
    for (uint32_t attempt = 0; attempt < 64; ++attempt)
    {
        std::string candidate = aura::GenerateProfileUid8(name, baseSalt + attempt);
        if (!IsOwnerUid(candidate) && FindProfile(candidate) == nullptr)
        {
            uid8 = std::move(candidate);
            break;
        }
    }
    if (uid8.empty())
        return false;

    aura::UserProfile p = aura::DefaultOwnerProfile();
    p.uid8 = uid8;
    p.displayName = name.empty() ? std::string("Player") : std::string(name);
    p.avatarId = static_cast<uint8_t>(avatarId % 12);
    p.accentColor = aura::ProfileAvatarPresetColor(p.avatarId);
    p.pinCombo = std::string(pinCombo);
    p.isOwner = false;
    aura::ClampUserProfile(p);

    _manifest.profiles.push_back(p);
    if (!Save())
    {
        _manifest.profiles.pop_back();
        return false;
    }

    if (outCreated)
        *outCreated = p;
    return true;
}

bool ProfileService::VerifyActivePinAttempt(std::string_view attempt) const
{
    return aura::VerifyKidLockPin(GetActiveProfile(), attempt);
}

bool ProfileService::VerifyPinForProfile(std::string_view uid8, std::string_view attempt) const
{
    const aura::UserProfile* target = FindProfile(uid8);
    if (!target)
        return false;
    return aura::VerifyKidLockPin(*target, attempt);
}

bool ProfileService::HasProfileFavoritesFile(std::string_view uid8) const
{
    if (_manifestCorrupt || !aura::IsStrictUid8Token(uid8))
        return false;
    std::string path = aura::ProfilePaths::FavoritesPath(aura::SanitizeProfileUid8(uid8));
    if (AtomicFatFile::RecoverValidatedStatus(path.c_str(), validateFavoritesFile, nullptr) ==
        AtomicFatFile::RecoverStatus::BlockedCorrupt)
    {
        return false;
    }
    return AtomicFatFile::ProbeFile(path.c_str()) == AtomicFatFile::FatProbeStatus::Regular;
}

ProfileFavoritesLoadStatus ProfileService::LoadProfileFavoritesDetailed(
    std::string_view uid8,
    std::vector<String<char, 256>>& outFavorites) const
{
    outFavorites.clear();
    if (_manifestCorrupt || !aura::IsStrictUid8Token(uid8))
        return ProfileFavoritesLoadStatus::CorruptOrIoError;
    std::string path = aura::ProfilePaths::FavoritesPath(aura::SanitizeProfileUid8(uid8));
    if (AtomicFatFile::RecoverValidatedStatus(path.c_str(), validateFavoritesFile, nullptr) ==
        AtomicFatFile::RecoverStatus::BlockedCorrupt)
    {
        return ProfileFavoritesLoadStatus::CorruptOrIoError;
    }

    const AtomicFatFile::FatProbeStatus probe = AtomicFatFile::ProbeFile(path.c_str());
    if (probe == AtomicFatFile::FatProbeStatus::Absent)
        return ProfileFavoritesLoadStatus::Missing;
    if (probe == AtomicFatFile::FatProbeStatus::Error)
        return ProfileFavoritesLoadStatus::CorruptOrIoError;

    std::string raw;
    if (!readFatFileString(path.c_str(), raw))
        return ProfileFavoritesLoadStatus::CorruptOrIoError;

    std::vector<std::string> parsedKeys;
    if (!aura::ParseProfileFavoritesJson(raw, parsedKeys))
        return ProfileFavoritesLoadStatus::CorruptOrIoError;

    outFavorites.reserve(parsedKeys.size());
    for (const auto& k : parsedKeys)
    {
        outFavorites.emplace_back(k.c_str());
    }
    return ProfileFavoritesLoadStatus::Loaded;
}

bool ProfileService::LoadProfileFavorites(
    std::string_view uid8,
    std::vector<String<char, 256>>& outFavorites) const
{
    return LoadProfileFavoritesDetailed(uid8, outFavorites) == ProfileFavoritesLoadStatus::Loaded;
}

bool ProfileService::SaveProfileFavorites(
    std::string_view uid8,
    const std::vector<String<char, 256>>& favorites) const
{
    if (_manifestCorrupt || !aura::IsStrictUid8Token(uid8))
        return false;
    const std::string cleanUid = aura::SanitizeProfileUid8(uid8);
    const std::string path = aura::ProfilePaths::FavoritesPath(cleanUid);

    std::vector<std::string> keys;
    keys.reserve(favorites.size());
    for (const auto& fav : favorites)
    {
        const char* s = fav.GetString();
        if (s && s[0] != '\0')
            keys.emplace_back(s);
    }

    const std::string out = aura::SerializeProfileFavoritesJson(cleanUid, keys);
    return AtomicFatFile::WriteValidated(
        path.c_str(),
        out.data(),
        static_cast<u32>(out.size()),
        validateFavoritesFile,
        nullptr);
}

bool ProfileService::SaveProfileFavoritesMerged(
    std::string_view uid8,
    const std::vector<String<char, 256>>& favorites,
    const std::vector<String<char, 256>>& removedKeys) const
{
    if (_manifestCorrupt || !aura::IsStrictUid8Token(uid8))
        return false;
    const std::string cleanUid = aura::SanitizeProfileUid8(uid8);
    const std::string path = aura::ProfilePaths::FavoritesPath(cleanUid);

    if (AtomicFatFile::RecoverValidatedStatus(path.c_str(), validateFavoritesFile, nullptr) ==
        AtomicFatFile::RecoverStatus::BlockedCorrupt)
    {
        return false;
    }

    const AtomicFatFile::FatProbeStatus probe = AtomicFatFile::ProbeFile(path.c_str());
    if (probe == AtomicFatFile::FatProbeStatus::Error)
        return false;

    std::vector<std::string> mergedKeys;
    mergedKeys.reserve(favorites.size());
    for (const auto& fav : favorites)
    {
        const char* s = fav.GetString();
        if (s && s[0] != '\0' &&
            std::find(mergedKeys.begin(), mergedKeys.end(), s) == mergedKeys.end())
        {
            mergedKeys.emplace_back(s);
        }
    }

    if (probe == AtomicFatFile::FatProbeStatus::Regular)
    {
        std::string raw;
        std::vector<std::string> existingKeys;
        if (!readFatFileString(path.c_str(), raw) ||
            !aura::ParseProfileFavoritesJson(raw, existingKeys))
        {
            return false;
        }

        for (const auto& existing : existingKeys)
        {
            if (existing.empty())
                continue;
            bool explicitlyRemoved = false;
            for (const auto& rem : removedKeys)
            {
                if (existing == rem.GetString())
                {
                    explicitlyRemoved = true;
                    break;
                }
            }
            if (explicitlyRemoved)
                continue;
            if (std::find(mergedKeys.begin(), mergedKeys.end(), existing) == mergedKeys.end())
                mergedKeys.push_back(existing);
        }
    }

    const std::string out = aura::SerializeProfileFavoritesJson(cleanUid, mergedKeys);
    return AtomicFatFile::WriteValidated(
        path.c_str(),
        out.data(),
        static_cast<u32>(out.size()),
        validateFavoritesFile,
        nullptr);
}

bool ProfileService::IsOwnerUid(std::string_view uid8)
{
    if (uid8.empty())
        return true;
    std::string clean = aura::SanitizeProfileUid8(uid8);
    return clean == "owner001" || clean == "owner";
}

bool ProfileService::ResolveEffectiveDsSavePath(
    bool isOwner,
    const char* uid8,
    const char* gameCode4,
    const char* romPath,
    char* outPath,
    size_t outPathSize)
{
    return aura_resolve_effective_ds_sav_path(isOwner, uid8, gameCode4, romPath, outPath, outPathSize);
}

MoveSaveOutcome ProfileService::CopyOrMoveDsSaveDetailed(
    const char* romPath,
    const char* gameCode,
    const char* fromUid,
    const char* toUid,
    bool moveFile,
    u8 saveSlot)
{
    sLastMoveResult = MoveSaveOutcome::Failed;
    if (!romPath || romPath[0] == '\0' || !fromUid || fromUid[0] == '\0' || !toUid || toUid[0] == '\0')
        return sLastMoveResult;

    if (!aura::IsStrictUid8Token(fromUid) || !aura::IsStrictUid8Token(toUid))
        return sLastMoveResult;
    bool fromIsOwner = IsOwnerUid(fromUid);
    bool toIsOwner = IsOwnerUid(toUid);
    const char* manifestPath = aura::ProfilePaths::ManifestPath();
    using Probe = AtomicFatFile::FatProbeStatus;
    const auto manifestProbe = AtomicFatFile::ProbeFile(manifestPath);
    if (manifestProbe == Probe::Error || saveSlot > 3) return sLastMoveResult;
    for (const char* suffix : {".bak", ".part"})
        if (AtomicFatFile::ProbeFile((std::string(manifestPath) + suffix).c_str()) != Probe::Absent)
            return sLastMoveResult;
    if (manifestProbe == Probe::Regular)
    {
        std::string json;
        aura::ProfilesManifest manifest;
        if (!readFatFileString(manifestPath, json) || !aura::ParseProfilesManifestJson(json, manifest))
            return sLastMoveResult;
        const auto findPlayer = [&](const char* uid) {
            return std::find_if(manifest.profiles.begin(), manifest.profiles.end(),
                [uid](const aura::UserProfile& p) { return strcasecmp(p.uid8.c_str(), uid) == 0; });
        };
        const auto from = findPlayer(fromUid);
        const auto to = findPlayer(toUid);
        if (from == manifest.profiles.end() || to == manifest.profiles.end())
            return sLastMoveResult;
        fromIsOwner = from->isOwner;
        toIsOwner = to->isOwner;
    }

    char srcPath[AURA_MAX_SAVE_PATH]{};
    char dstPath[AURA_MAX_SAVE_PATH]{};
    if (!aura_resolve_ds_slot_save_path(fromIsOwner, fromUid, gameCode, romPath, saveSlot, srcPath, sizeof(srcPath)))
        return sLastMoveResult;
    if (!aura_resolve_ds_slot_save_path(toIsOwner, toUid, gameCode, romPath, saveSlot, dstPath, sizeof(dstPath)))
        return sLastMoveResult;

    if (AtomicFatFile::ProbeFile(srcPath) != AtomicFatFile::FatProbeStatus::Regular)
        return sLastMoveResult;
    // Do not guess between legacy aliases, or overwrite a save bound to a different ROM.
    const auto conflict = [&](bool owner, const char* uid, const char* path) {
        if (owner) return false;
        LegacySaveConflict legacy{};
        if (SaveSlotManager::DiscoverLegacyCrc8Save(false, uid, gameCode, romPath, saveSlot, legacy)) return true;
        const auto binding = SaveSlotManager::CheckOrBindSaveRom(path, romPath, false);
        return binding == AURA_BIND_COLLISION || binding == AURA_BIND_ERROR;
    };
    if (conflict(fromIsOwner, fromUid, srcPath) || conflict(toIsOwner, toUid, dstPath))
        return sLastMoveResult;
    if (strcasecmp(srcPath, dstPath) == 0)
    {
        sLastMoveResult = moveFile ? MoveSaveOutcome::Moved : MoveSaveOutcome::Copied;
        return sLastMoveResult;
    }

    if (!toIsOwner)
    {
        const auto binding = SaveSlotManager::CheckOrBindSaveRom(dstPath, romPath, true);
        if (binding == AURA_BIND_COLLISION || binding == AURA_BIND_ERROR)
            return sLastMoveResult;
    }

    u32 srcSize = 0;
    u64 srcHash = 0;
    if (!AtomicFatFile::ComputeFileSizeAndFnv1a64(srcPath, srcSize, srcHash))
        return sLastMoveResult;

    // R2-03: Distinguish confirmed FR_NO_FILE from transient f_stat errors before skipping
    // archival, and allocate monotonic unique .prev_<n>.sav generations instead of overwriting.
    const AtomicFatFile::FatProbeStatus dstProbe = AtomicFatFile::ProbeFile(dstPath);
    if (dstProbe == AtomicFatFile::FatProbeStatus::Error)
        return sLastMoveResult;

    if (dstProbe == AtomicFatFile::FatProbeStatus::Regular)
    {
        u32 dstSize = 0;
        u64 dstHash = 0;
        const bool dstHasHash = AtomicFatFile::ComputeFileSizeAndFnv1a64(dstPath, dstSize, dstHash);
        if (!dstHasHash || dstSize != srcSize || dstHash != srcHash)
        {
            char prevPath[304]{};
            if (AtomicFatFile::AllocateNextPrevGenerationPath(dstPath, prevPath, sizeof(prevPath)) !=
                AtomicFatFile::PrevGenAllocStatus::Allocated)
            {
                return sLastMoveResult;
            }
            if (!AtomicFatFile::CopyAndVerify(dstPath, prevPath))
                return sLastMoveResult;
        }
    }

    // Never unlink srcPath until dstPath has been independently reopened and verified (size + FNV-1a).
    if (!AtomicFatFile::CopyAndVerify(srcPath, dstPath))
        return sLastMoveResult;

    if (!moveFile)
    {
        sLastMoveResult = MoveSaveOutcome::Copied;
        return sLastMoveResult;
    }

    if (!AtomicFatFile::ValidateFileSizeAndFnv1a64(dstPath, srcSize, srcHash))
        return sLastMoveResult;

    // P0-08: Refuse destructive source unlink when hardware media durability is unproven (e.g., DLDI).
    if (!hasProvenMediaDurability())
    {
        sLastMoveResult = MoveSaveOutcome::MovedSourceRetained;
        return sLastMoveResult;
    }

    sLastMoveResult = (f_unlink(srcPath) == FR_OK)
        ? MoveSaveOutcome::Moved
        : MoveSaveOutcome::MovedSourceRetained;
    return sLastMoveResult;
}

MoveSaveOutcome ProfileService::GetLastMoveResult()
{
    return sLastMoveResult;
}

const char* ProfileService::FormatMoveSaveOutcome(MoveSaveOutcome outcome)
{
    switch (outcome)
    {
        case MoveSaveOutcome::Copied:
            return "Copied";
        case MoveSaveOutcome::Moved:
            return "Moved";
        case MoveSaveOutcome::MovedSourceRetained:
            return "Copied (original kept)";
        case MoveSaveOutcome::Failed:
        default:
            return "Save transfer failed";
    }
}

bool ProfileService::CopyOrMoveDsSaveBetweenProfiles(
    const char* romPath,
    const char* gameCode,
    const char* fromUid,
    const char* toUid,
    bool moveFile,
    u8 saveSlot)
{
    const MoveSaveOutcome outcome = CopyOrMoveDsSaveDetailed(romPath, gameCode, fromUid, toUid, moveFile, saveSlot);
    return outcome == MoveSaveOutcome::Copied || outcome == MoveSaveOutcome::Moved;
}

SharedSaveStatus ProfileService::EvaluateSharedSaveStatus(
    bool isNdsRom,
    bool isDsiWare,
    bool isHomebrew,
    bool isCartOrNand,
    bool isVerifiedNdsSave)
{
    SharedSaveStatus status{};
    status.isDsiWare = isDsiWare;
    status.isHomebrew = isHomebrew;
    status.isVerifiedNdsSave = isNdsRom && isVerifiedNdsSave;
    status.isSharedSave = !isNdsRom
        || !isVerifiedNdsSave
        || aura::IsSharedSaveNoticeRequired(isDsiWare, isHomebrew, isCartOrNand, isDsiWare);
    status.label = GetSharedSaveIndicatorLabel(status.isSharedSave);
    return status;
}

SharedSaveStatus ProfileService::InspectRomSharedSaveStatus(const char* romPath, bool isNdsRom)
{
    if (!isNdsRom || !romPath || romPath[0] == '\0')
        return EvaluateSharedSaveStatus(false, false, false, false, false);

    bool isDsiWare = endsWithNoCase(romPath, ".dsi");
    bool isHomebrew = false;
    bool isVerified = false;

    File f;
    if (f.Open(romPath, FA_READ | FA_OPEN_EXISTING) == FR_OK)
    {
        const u32 sz = f.GetSize();
        if (sz >= 0x40)
        {
            u8 hdr[0x240]{};
            const u32 toRead = (sz >= sizeof(hdr)) ? static_cast<u32>(sizeof(hdr)) : 0x40u;
            if (f.ReadExact(hdr, toRead))
            {
                char gameCode[5]{};
                memcpy(gameCode, hdr + 0x0C, 4);
                const u8 unitCode = hdr[0x12];
                const u32 arm9Offset = readLe32(hdr + 0x20);
                const u32 titleIdHigh = (toRead >= 0x238u) ? readLe32(hdr + 0x234) : 0u;

                if (titleIdHigh == 0x00030004u ||
                    titleIdHigh == 0x00030005u ||
                    titleIdHigh == 0x00030015u ||
                    titleIdHigh == 0x00030017u ||
                    unitCode == 0x03u)
                {
                    isDsiWare = true;
                }

                const bool badCodeChars = !isAsciiAlnum(gameCode[0]) || !isAsciiAlnum(gameCode[1])
                    || !isAsciiAlnum(gameCode[2]) || !isAsciiAlnum(gameCode[3]);
                const bool passCode = (strncmp(gameCode, "PASS", 4) == 0);
                const bool lowArm9 = (arm9Offset > 0u && arm9Offset < 0x4000u);

                if (badCodeChars || passCode || lowArm9)
                {
                    isHomebrew = true;
                }

                isVerified = !isDsiWare && !isHomebrew;
            }
        }
        f.Close();
    }

    return EvaluateSharedSaveStatus(true, isDsiWare, isHomebrew, false, isVerified);
}

const char* ProfileService::GetSharedSaveIndicatorLabel(bool isSharedSave)
{
    return isSharedSave ? "Shared Save" : "";
}
