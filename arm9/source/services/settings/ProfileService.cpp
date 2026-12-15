#include "common.h"
#include "ProfileService.h"

#include "aura/aura_resolve_save.h"
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "fat/AtomicFatFile.h"
#include "fat/File.h"
#include "fat/ff.h"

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

    bool parseFavoritesJsonArray(const std::string& raw, std::vector<String<char, 256>>* outFavorites)
    {
        size_t pos = aura::detail::SkipWs(raw, 0);
        if (pos >= raw.size() || raw[pos] != '[')
            return false;
        ++pos;

        bool expectEntryOrClose = true;
        while (pos < raw.size())
        {
            pos = aura::detail::SkipWs(raw, pos);
            if (pos >= raw.size())
                return false;
            if (raw[pos] == ']')
            {
                pos = aura::detail::SkipWs(raw, pos + 1);
                return pos == raw.size();
            }
            if (!expectEntryOrClose)
            {
                if (raw[pos] != ',')
                    return false;
                ++pos;
                expectEntryOrClose = true;
                continue;
            }
            std::string entry;
            if (!aura::detail::ParseJsonString(raw, pos, entry))
                return false;
            if (outFavorites && !entry.empty() && outFavorites->size() < 64)
                outFavorites->emplace_back(entry.c_str());
            expectEntryOrClose = false;
        }
        return false;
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
        return parseFavoritesJsonArray(raw, nullptr);
    }

    std::string escapeJsonString(const char* s)
    {
        std::string out;
        if (!s)
            return out;
        for (size_t i = 0; s[i] != '\0'; ++i)
        {
            char c = s[i];
            if (c == '"' || c == '\\')
            {
                out.push_back('\\');
                out.push_back(c);
            }
            else if (static_cast<unsigned char>(c) >= 32)
            {
                out.push_back(c);
            }
        }
        return out;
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

    bool allProfilesOk = true;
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
            allProfilesOk = false;
        }
    }

    rtos_unlockMutex(&_mutex);
    return allProfilesOk;
}

bool ProfileService::ResetCorruptManifestToDefault()
{
    rtos_lockMutex(&_mutex);
    setFallbackOwnerManifest(_manifest);
    _autoSeeded = true;
    _manifestCorrupt = false;
    _manifestLoadStatus = aura::ManifestLoadStatus::Loaded;
    rtos_unlockMutex(&_mutex);
    return Save();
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
    std::string path = aura::ProfilePaths::FavoritesPath(aura::SanitizeProfileUid8(uid8));
    AtomicFatFile::RecoverValidated(path.c_str(), validateFavoritesFile, nullptr);
    FILINFO st{};
    return f_stat(path.c_str(), &st) == FR_OK && (st.fattrib & AM_DIR) == 0;
}

bool ProfileService::LoadProfileFavorites(
    std::string_view uid8,
    std::vector<String<char, 256>>& outFavorites) const
{
    outFavorites.clear();
    std::string path = aura::ProfilePaths::FavoritesPath(aura::SanitizeProfileUid8(uid8));
    AtomicFatFile::RecoverValidated(path.c_str(), validateFavoritesFile, nullptr);

    std::string raw;
    if (!readFatFileString(path.c_str(), raw))
        return false;

    return parseFavoritesJsonArray(raw, &outFavorites);
}

bool ProfileService::SaveProfileFavorites(
    std::string_view uid8,
    const std::vector<String<char, 256>>& favorites) const
{
    std::string path = aura::ProfilePaths::FavoritesPath(aura::SanitizeProfileUid8(uid8));
    std::string out = "[\n";
    for (size_t i = 0; i < favorites.size(); ++i)
    {
        out += "  \"";
        out += escapeJsonString(favorites[i].GetString());
        out += '"';
        if (i + 1 < favorites.size())
            out.push_back(',');
        out.push_back('\n');
    }
    out += "]\n";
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

    const bool fromIsOwner = IsOwnerUid(fromUid);
    const bool toIsOwner = IsOwnerUid(toUid);

    char srcPath[260]{};
    char dstPath[260]{};
    if (!aura_resolve_ds_slot_save_path(fromIsOwner, fromUid, gameCode, romPath, saveSlot, srcPath, sizeof(srcPath)))
        return sLastMoveResult;
    if (!aura_resolve_ds_slot_save_path(toIsOwner, toUid, gameCode, romPath, saveSlot, dstPath, sizeof(dstPath)))
        return sLastMoveResult;

    if (strcasecmp(srcPath, dstPath) == 0)
    {
        sLastMoveResult = moveFile ? MoveSaveOutcome::Moved : MoveSaveOutcome::Copied;
        return sLastMoveResult;
    }

    u32 srcSize = 0;
    u64 srcHash = 0;
    if (!AtomicFatFile::ComputeFileSizeAndFnv1a64(srcPath, srcSize, srcHash))
        return sLastMoveResult;

    // Preserve any differing pre-existing destination save as <dst>.prev.sav before replacing.
    FILINFO dstSt{};
    if (f_stat(dstPath, &dstSt) == FR_OK && (dstSt.fattrib & AM_DIR) == 0)
    {
        u32 dstSize = 0;
        u64 dstHash = 0;
        const bool dstHasHash = AtomicFatFile::ComputeFileSizeAndFnv1a64(dstPath, dstSize, dstHash);
        if (!dstHasHash || dstSize != srcSize || dstHash != srcHash)
        {
            char prevPath[304]{};
            const int prevLen = mini_snprintf(prevPath, sizeof(prevPath), "%s.prev.sav", dstPath);
            if (prevLen <= 0 || prevLen >= static_cast<int>(sizeof(prevPath)))
                return sLastMoveResult;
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
            return "Copied; source kept - delete failed";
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
