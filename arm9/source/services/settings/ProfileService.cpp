#include "common.h"
#include "ProfileService.h"

#include "aura/aura_resolve_save.h"
#include "core/mini-printf.h"
#include "core/StringUtil.h"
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
    constexpr u32 kCopyChunkBytes = 4096u;

    void ensureDirIfMissing(const char* dir)
    {
        if (!dir || dir[0] == '\0')
            return;
        FILINFO st{};
        if (f_stat(dir, &st) != FR_OK)
            f_mkdir(dir);
    }

    void ensureParentDirs(const char* filePath)
    {
        if (!filePath || filePath[0] == '\0')
            return;
        char buf[280]{};
        size_t len = strlen(filePath);
        if (len == 0 || len >= sizeof(buf))
            return;
        memcpy(buf, filePath, len + 1);

        for (size_t i = 1; i < len; ++i)
        {
            if (buf[i] == '/')
            {
                buf[i] = '\0';
                ensureDirIfMissing(buf);
                buf[i] = '/';
            }
        }
    }

    void recoverAtomicFatFile(const char* dstPath)
    {
        if (!dstPath || dstPath[0] == '\0')
            return;
        char partPath[296]{};
        char bakPath[296]{};
        mini_snprintf(partPath, sizeof(partPath), "%s.part", dstPath);
        mini_snprintf(bakPath, sizeof(bakPath), "%s.bak", dstPath);

        FILINFO st{};
        if (f_stat(partPath, &st) == FR_OK)
            f_unlink(partPath);

        const bool dstExists = (f_stat(dstPath, &st) == FR_OK);
        const bool bakExists = (f_stat(bakPath, &st) == FR_OK);
        if (!dstExists && bakExists)
            f_rename(bakPath, dstPath);
        else if (dstExists && bakExists)
            f_unlink(bakPath);
    }

    bool commitPartWithBackup(const char* partPath, const char* dstPath)
    {
        char bakPath[296]{};
        mini_snprintf(bakPath, sizeof(bakPath), "%s.bak", dstPath);

        FILINFO existing{};
        const bool hadOrig = (f_stat(dstPath, &existing) == FR_OK);
        if (hadOrig)
        {
            FILINFO bakSt{};
            if (f_stat(bakPath, &bakSt) == FR_OK)
                f_unlink(bakPath);
            if (f_rename(dstPath, bakPath) != FR_OK)
            {
                f_unlink(partPath);
                return false;
            }
        }

        if (f_rename(partPath, dstPath) != FR_OK)
        {
            if (hadOrig)
                f_rename(bakPath, dstPath);
            f_unlink(partPath);
            return false;
        }

        if (hadOrig)
            f_unlink(bakPath);
        return true;
    }

    bool atomicWriteFatString(const char* dstPath, const char* data, u32 len)
    {
        if (!dstPath || dstPath[0] == '\0')
            return false;
        ensureParentDirs(dstPath);

        char partPath[296]{};
        mini_snprintf(partPath, sizeof(partPath), "%s.part", dstPath);

        {
            File f;
            if (f.Open(partPath, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
                return false;
            u32 wrote = 0;
            if (len > 0 && (f.Write(data, len, wrote) != FR_OK || wrote != len))
            {
                f.Close();
                f_unlink(partPath);
                return false;
            }
            if (f.Sync() != FR_OK)
            {
                f.Close();
                f_unlink(partPath);
                return false;
            }
            if (f.Close() != FR_OK)
            {
                f_unlink(partPath);
                return false;
            }
        }

        return commitPartWithBackup(partPath, dstPath);
    }

    bool atomicCopyFatFile(const char* srcPath, const char* dstPath)
    {
        if (!srcPath || !dstPath || srcPath[0] == '\0' || dstPath[0] == '\0')
            return false;

        FILINFO srcInfo{};
        if (f_stat(srcPath, &srcInfo) != FR_OK || (srcInfo.fattrib & AM_DIR) != 0)
            return false;

        ensureParentDirs(dstPath);

        char partPath[296]{};
        mini_snprintf(partPath, sizeof(partPath), "%s.part", dstPath);

        {
            File src;
            if (src.Open(srcPath, FA_READ | FA_OPEN_EXISTING) != FR_OK)
                return false;

            File dst;
            if (dst.Open(partPath, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
                return false;

            auto buf = std::make_unique<u8[]>(kCopyChunkBytes);
            u32 remaining = src.GetSize();
            bool ok = true;
            while (remaining > 0)
            {
                u32 chunk = (remaining < kCopyChunkBytes) ? remaining : kCopyChunkBytes;
                u32 readBytes = 0;
                u32 writtenBytes = 0;
                if (src.Read(buf.get(), chunk, readBytes) != FR_OK || readBytes == 0 ||
                    dst.Write(buf.get(), readBytes, writtenBytes) != FR_OK || writtenBytes != readBytes)
                {
                    ok = false;
                    break;
                }
                remaining -= readBytes;
            }

            if (ok && dst.Sync() != FR_OK)
                ok = false;

            src.Close();
            if (dst.Close() != FR_OK)
                ok = false;

            if (!ok)
            {
                f_unlink(partPath);
                return false;
            }
        }

        return commitPartWithBackup(partPath, dstPath);
    }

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
        return true;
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
        _manifest.schemaVersion = aura::ProfilesManifest::kSchemaVersion;
        _manifest.profiles.push_back(aura::DefaultOwnerProfile());
        _manifest.activeUid = _manifest.profiles[0].uid8;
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

    const char* manifestPath = aura::ProfilePaths::ManifestPath();
    recoverAtomicFatFile(manifestPath);

    FILINFO st{};
    if (f_stat(manifestPath, &st) != FR_OK)
    {
        _manifest = aura::ProfilesManifest{};
        _manifest.profiles.push_back(aura::DefaultOwnerProfile());
        _manifest.activeUid = _manifest.profiles[0].uid8;
        _autoSeeded = true;
        rtos_unlockMutex(&_mutex);
        return Save();
    }

    std::string rawJson;
    if (!readFatFileString(manifestPath, rawJson))
    {
        _manifest = aura::ProfilesManifest{};
        EnsureValidManifest();
        rtos_unlockMutex(&_mutex);
        return false;
    }

    aura::ProfilesManifest parsed;
    if (!aura::ParseProfilesManifestJson(rawJson, parsed))
    {
        _manifest = aura::ProfilesManifest{};
        EnsureValidManifest();
        rtos_unlockMutex(&_mutex);
        return false;
    }

    for (auto& p : parsed.profiles)
    {
        std::string pPath = aura::ProfilePaths::ProfileJsonPath(p.uid8);
        recoverAtomicFatFile(pPath.c_str());
    }

    _manifest = std::move(parsed);
    EnsureValidManifest();
    rtos_unlockMutex(&_mutex);
    return true;
}

bool ProfileService::Save() const
{
    rtos_lockMutex(&_mutex);

    aura::ProfilesManifest snapshot = _manifest;
    if (snapshot.profiles.empty())
    {
        snapshot.profiles.push_back(aura::DefaultOwnerProfile());
        snapshot.activeUid = snapshot.profiles[0].uid8;
    }

    const std::string manifestJson = aura::SerializeProfilesManifestJson(snapshot);
    if (!atomicWriteFatString(
            aura::ProfilePaths::ManifestPath(),
            manifestJson.data(),
            static_cast<u32>(manifestJson.size())))
    {
        rtos_unlockMutex(&_mutex);
        return false;
    }

    bool allProfilesOk = true;
    for (const auto& p : snapshot.profiles)
    {
        const std::string pPath = aura::ProfilePaths::ProfileJsonPath(p.uid8);
        const std::string pJson = aura::SerializeProfileJson(p);
        if (!atomicWriteFatString(pPath.c_str(), pJson.data(), static_cast<u32>(pJson.size())))
        {
            allProfilesOk = false;
        }
    }

    rtos_unlockMutex(&_mutex);
    return allProfilesOk;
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
    const aura::UserProfile* target = FindProfile(uid8);
    if (!target)
        return false;

    if (!aura::VerifyKidLockPin(*target, pinAttempt))
        return false;

    _manifest.activeUid = target->uid8;
    return Save();
}

bool ProfileService::CreateProfile(
    std::string_view name,
    uint8_t avatarId,
    std::string_view pinCombo,
    aura::UserProfile* outCreated)
{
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
    recoverAtomicFatFile(path.c_str());
    FILINFO st{};
    return f_stat(path.c_str(), &st) == FR_OK && (st.fattrib & AM_DIR) == 0;
}

bool ProfileService::LoadProfileFavorites(
    std::string_view uid8,
    std::vector<String<char, 256>>& outFavorites) const
{
    outFavorites.clear();
    std::string path = aura::ProfilePaths::FavoritesPath(aura::SanitizeProfileUid8(uid8));
    recoverAtomicFatFile(path.c_str());

    std::string raw;
    if (!readFatFileString(path.c_str(), raw))
        return false;

    size_t pos = aura::detail::SkipWs(raw, 0);
    if (pos >= raw.size() || raw[pos] != '[')
        return false;
    ++pos;

    while (pos < raw.size())
    {
        pos = aura::detail::SkipWs(raw, pos);
        if (pos >= raw.size())
            break;
        if (raw[pos] == ']')
            return true;
        if (raw[pos] == ',')
        {
            ++pos;
            continue;
        }
        std::string entry;
        if (!aura::detail::ParseJsonString(raw, pos, entry))
            return false;
        if (!entry.empty() && outFavorites.size() < 64)
            outFavorites.emplace_back(entry.c_str());
    }
    return false;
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
    return atomicWriteFatString(path.c_str(), out.data(), static_cast<u32>(out.size()));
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

bool ProfileService::CopyOrMoveDsSaveBetweenProfiles(
    const char* romPath,
    const char* gameCode,
    const char* fromUid,
    const char* toUid,
    bool moveFile)
{
    if (!romPath || romPath[0] == '\0' || !fromUid || fromUid[0] == '\0' || !toUid || toUid[0] == '\0')
        return false;

    const bool fromIsOwner = IsOwnerUid(fromUid);
    const bool toIsOwner = IsOwnerUid(toUid);

    char srcPath[260]{};
    char dstPath[260]{};
    if (!aura_resolve_effective_ds_sav_path(fromIsOwner, fromUid, gameCode, romPath, srcPath, sizeof(srcPath)))
        return false;
    if (!aura_resolve_effective_ds_sav_path(toIsOwner, toUid, gameCode, romPath, dstPath, sizeof(dstPath)))
        return false;

    if (strcasecmp(srcPath, dstPath) == 0)
        return true;

    if (!atomicCopyFatFile(srcPath, dstPath))
        return false;

    if (moveFile)
        f_unlink(srcPath);

    return true;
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
