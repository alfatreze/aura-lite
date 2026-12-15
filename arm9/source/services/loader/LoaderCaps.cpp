#include "common.h"
#include "LoaderCaps.h"
#include "aura/aura_hotkeys.h"
#include "aura/aura_resolve_save.h"
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "fat/File.h"

#if !defined(__NDS__)
#include "host_fs.h"
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <string>
#include <vector>

namespace
{
    constexpr const char* kLaunchStatePath = "/_aura/state/launch.json";
    constexpr const char* kOwnerPlaytimePath = "/_aura/playtime.txt";

    void ensureDirIfMissing(const char* dir)
    {
        FILINFO st{};
        if (f_stat(dir, &st) != FR_OK)
            f_mkdir(dir);
    }

    void ensureParentDirs(const char* filePath)
    {
        if (!filePath)
            return;
        char buf[260]{};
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

    bool atomicCopyFatFile(const char* srcPath, const char* dstPath)
    {
        File src;
        if (src.Open(srcPath, FA_READ | FA_OPEN_EXISTING) != FR_OK)
            return false;
        u32 total = src.GetSize();
        if (total == 0 || total > 64 * 1024)
            return false;

        std::vector<u8> buf(total);
        if (!src.ReadExact(buf.data(), total))
            return false;
        src.Close();

        char tmpPath[260]{};
        mini_snprintf(tmpPath, sizeof(tmpPath), "%s.tmp", dstPath);
        {
            File tmp;
            if (tmp.Open(tmpPath, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
                return false;
            u32 wrote = 0;
            if (tmp.Write(buf.data(), total, wrote) != FR_OK || wrote != total)
            {
                tmp.Close();
                f_unlink(tmpPath);
                return false;
            }
            tmp.Sync();
        }
        FILINFO existing{};
        if (f_stat(dstPath, &existing) == FR_OK)
            f_unlink(dstPath);
        if (f_rename(tmpPath, dstPath) != FR_OK)
        {
            f_unlink(tmpPath);
            return false;
        }
        return true;
    }

    bool atomicWriteFatString(const char* dstPath, const char* data, u32 len)
    {
        ensureParentDirs(dstPath);
        char partPath[280]{};
        char bakPath[280]{};
        mini_snprintf(partPath, sizeof(partPath), "%s.part", dstPath);
        mini_snprintf(bakPath, sizeof(bakPath), "%s.bak", dstPath);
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
            f.Sync();
        }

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

#if defined(__NDS__)
    void recoverAtomicFatFile(const char* dstPath)
    {
        char partPath[280]{};
        char bakPath[280]{};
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
#endif

    bool isOwnerProfileUid(const char* uid8)
    {
        if (!uid8 || uid8[0] == '\0')
            return true;
        return strcasecmp(uid8, "owner001") == 0 || strcasecmp(uid8, "owner") == 0;
    }

    void buildProfilePlaytimePath(const char* uid8, char* outPath, size_t outSize)
    {
        if (isOwnerProfileUid(uid8))
        {
            StringUtil::Copy(outPath, kOwnerPlaytimePath, static_cast<u32>(outSize));
            return;
        }
        char cleanUid[9]{};
        aura_sanitize_uid8(uid8, cleanUid);
        mini_snprintf(outPath, outSize, "/_aura/p/%s/playtime.txt", cleanUid);
    }

    bool recordPlaytimeToPath(const char* playtimePath, const char* gameCode, u32 durationMinutes)
    {
        if (!playtimePath || !gameCode || gameCode[0] == '\0')
            return false;

        struct Entry
        {
            std::string code;
            u32 minutes;
        };
        std::vector<Entry> rows;

        {
            File f;
            if (f.Open(playtimePath, FA_READ | FA_OPEN_EXISTING) == FR_OK)
            {
                u32 sz = f.GetSize();
                if (sz > 0 && sz < 32 * 1024)
                {
                    std::string text(sz, '\0');
                    if (f.ReadExact(text.data(), sz))
                    {
                        size_t pos = 0;
                        while (pos < text.size())
                        {
                            size_t end = text.find('\n', pos);
                            if (end == std::string::npos) end = text.size();
                            std::string line = text.substr(pos, end - pos);
                            if (!line.empty() && line.back() == '\r') line.pop_back();
                            size_t eq = line.find('=');
                            if (eq != std::string::npos && eq > 0)
                            {
                                rows.push_back(Entry {
                                    line.substr(0, eq),
                                    static_cast<u32>(strtoul(line.substr(eq + 1).c_str(), nullptr, 10))
                                });
                            }
                            pos = end + 1;
                        }
                    }
                }
            }
        }

        bool updated = false;
        for (auto& r : rows)
        {
            if (r.code == gameCode)
            {
                r.minutes += durationMinutes;
                updated = true;
                break;
            }
        }
        if (!updated)
        {
            rows.push_back(Entry { gameCode, durationMinutes });
        }

        std::string out;
        for (const auto& r : rows)
        {
            char lineBuf[96]{};
            int n = mini_snprintf(lineBuf, sizeof(lineBuf), "%s=%lu\n", r.code.c_str(), static_cast<unsigned long>(r.minutes));
            if (n > 0) out.append(lineBuf, static_cast<size_t>(n));
        }

        return atomicWriteFatString(playtimePath, out.data(), static_cast<u32>(out.size()));
    }

    u32 loadPlaytimeFromPath(const char* playtimePath, const char* gameCode)
    {
        if (!playtimePath || !gameCode || gameCode[0] == '\0')
            return 0;

        File f;
        if (f.Open(playtimePath, FA_READ | FA_OPEN_EXISTING) != FR_OK)
            return 0;

        u32 sz = f.GetSize();
        if (sz == 0 || sz >= 32 * 1024)
            return 0;

        std::string text(sz, '\0');
        if (!f.ReadExact(text.data(), sz))
            return 0;

        size_t pos = 0;
        while (pos < text.size())
        {
            size_t end = text.find('\n', pos);
            if (end == std::string::npos) end = text.size();
            std::string line = text.substr(pos, end - pos);
            if (!line.empty() && line.back() == '\r') line.pop_back();
            size_t eq = line.find('=');
            if (eq != std::string::npos && line.substr(0, eq) == gameCode)
            {
                return static_cast<u32>(strtoul(line.substr(eq + 1).c_str(), nullptr, 10));
            }
            pos = end + 1;
        }
        return 0;
    }
}

LoaderCapabilities DetectLoaderCaps(bool isDsiSdMode, bool hasPicoLoaderBins, bool hasNdsBootstrapNds)
{
    if (isDsiSdMode && hasNdsBootstrapNds)
    {
        return LoaderCapabilities {
            LoaderBackend::NdsBootstrap3dsSd,
            true,
            true,
            true,
            true,
            "nds-bootstrap (3DS/DSi SD)"
        };
    }
    if (hasPicoLoaderBins || !hasNdsBootstrapNds)
    {
        return LoaderCapabilities {
            LoaderBackend::PicoLoader,
            true,
            true,
            true,
            false,
            "Pico-Loader"
        };
    }
    return LoaderCapabilities {
        LoaderBackend::NdsBootstrap3dsSd,
        true,
        true,
        true,
        true,
        "nds-bootstrap"
    };
}

bool PrepareNdsBootstrapLaunchSafe(const char* romPath, const char* savePath, bool widescreen)
{
    if (!romPath || romPath[0] == 0)
        return false;

    ensureDirIfMissing("/_aura");
    ensureDirIfMissing("/_aura/backups");
    ensureDirIfMissing("/_aura/saves");
    ensureDirIfMissing("/_nds");

    static constexpr const char* kGlobalIni = "/_nds/nds-bootstrap.ini";
    static constexpr const char* kBackupIni = "/_aura/backups/nds-bootstrap.ini.bak";

    FILINFO stGlobal{};
    FILINFO stBak{};
    if (f_stat(kGlobalIni, &stGlobal) == FR_OK && f_stat(kBackupIni, &stBak) != FR_OK)
    {
        if (!atomicCopyFatFile(kGlobalIni, kBackupIni))
            return false;
    }

    char iniBuf[768]{};
    int len = mini_snprintf(
        iniBuf,
        sizeof(iniBuf),
        "[NDS-BOOTSTRAP]\n"
        "NDS_PATH = %s\n"
        "SAVE_PATH = %s\n"
        "LANGUAGE = -1\n"
        "DSI_MODE = 0\n"
        "BOOST_CPU = 1\n"
        "BOOST_VRAM = 1\n"
        "WIDESCREEN = %d\n",
        romPath,
        (savePath && savePath[0]) ? savePath : "/_aura/saves/default.sav",
        widescreen ? 1 : 0);
    if (len <= 0 || len >= static_cast<int>(sizeof(iniBuf)))
        return false;

    return atomicWriteFatString(kGlobalIni, iniBuf, static_cast<u32>(len));
}

bool RecordRasalopaPlaytimeSession(const char* gameCode, u32 durationMinutes)
{
    return recordPlaytimeToPath(kOwnerPlaytimePath, gameCode, durationMinutes);
}

u32 LoadRasalopaPlaytimeTotal(const char* gameCode)
{
    return loadPlaytimeFromPath(kOwnerPlaytimePath, gameCode);
}

bool RecordRasalopaPlaytimeSessionForProfile(const char* uid8, const char* gameCode, u32 durationMinutes)
{
    char path[128]{};
    buildProfilePlaytimePath(uid8, path, sizeof(path));
    return recordPlaytimeToPath(path, gameCode, durationMinutes);
}

u32 LoadRasalopaPlaytimeTotalForProfile(const char* uid8, const char* gameCode)
{
    char path[128]{};
    buildProfilePlaytimePath(uid8, path, sizeof(path));
    return loadPlaytimeFromPath(path, gameCode);
}

bool SaveAuraLaunchStateAtomic(const AuraLaunchState& state)
{
    ensureParentDirs(kLaunchStatePath);
#if !defined(__NDS__)
    std::string hostPath = HostFs::ResolvePath(kLaunchStatePath);
    return aura_save_launch_state_atomic(hostPath.c_str(), &state);
#else
    char jsonBuf[1024]{};
    if (!aura_serialize_launch_state_json(&state, jsonBuf, sizeof(jsonBuf)))
        return false;
    return atomicWriteFatString(kLaunchStatePath, jsonBuf, static_cast<u32>(strlen(jsonBuf)));
#endif
}

bool LoadAndConsumeAuraLaunchState(AuraLaunchState& outState)
{
#if !defined(__NDS__)
    std::string hostPath = HostFs::ResolvePath(kLaunchStatePath);
    return aura_load_and_consume_launch_state(hostPath.c_str(), &outState);
#else
    memset(&outState, 0, sizeof(outState));
    recoverAtomicFatFile(kLaunchStatePath);

    File f;
    if (f.Open(kLaunchStatePath, FA_READ | FA_OPEN_EXISTING) != FR_OK)
        return false;
    u32 sz = f.GetSize();
    if (sz == 0 || sz >= 1024)
    {
        f.Close();
        f_unlink(kLaunchStatePath);
        return false;
    }
    char buf[1024]{};
    u32 bytesRead = 0;
    const bool readOk = (f.Read(buf, sz, bytesRead) == FR_OK && bytesRead > 0);
    f.Close();
    f_unlink(kLaunchStatePath);
    if (!readOk)
        return false;
    buf[bytesRead < sizeof(buf) ? bytesRead : (sizeof(buf) - 1)] = '\0';
    return aura_parse_launch_state_json(buf, &outState);
#endif
}

bool ConsumeLaunchStateAndCreditPlaytime(u32 playFrames, AuraLaunchState* outConsumedState)
{
    AuraLaunchState st{};
    if (!LoadAndConsumeAuraLaunchState(st))
        return false;

    if (outConsumedState)
        *outConsumedState = st;

    if (!st.valid || playFrames == 0 || st.gameCode[0] == '\0')
        return true;

    u32 minutes = playFrames / 3600u;
    if (minutes == 0)
        minutes = 1u;

    return RecordRasalopaPlaytimeSessionForProfile(st.uid8, st.gameCode, minutes);
}

bool ProcessBootPlaytimeReturn(int argc, const char* const* argv, AuraLaunchState* outConsumedState)
{
    uint32_t frames = 0;
    const bool hasFrames = aura_parse_playframes_arg(argc, argv, &frames);
    return ConsumeLaunchStateAndCreditPlaytime(hasFrames ? frames : 0u, outConsumedState);
}

bool PreparePicoLoaderNdsLaunch(
    const char* uid8,
    bool isOwner,
    const char* romPath,
    const char* gameCode4,
    const char* ownerSlotSaveOverride,
    u16 quickReturnMask,
    u16 igmMask,
    u16 rtsMask,
    char* outSavePath,
    size_t outSavePathSize,
    char* outError,
    size_t outErrorSize)
{
    if (!romPath || romPath[0] == '\0' || !outSavePath || outSavePathSize == 0)
    {
        if (outError && outErrorSize > 0)
            mini_snprintf(outError, outErrorSize, "Invalid launch parameters");
        return false;
    }

    if (!aura_validate_hotkey_set(quickReturnMask, igmMask, rtsMask, outError, outErrorSize))
        return false;

    if (!aura_resolve_save(isOwner, uid8, gameCode4, romPath, outSavePath, outSavePathSize))
    {
        if (outError && outErrorSize > 0)
            mini_snprintf(outError, outErrorSize, "Failed to resolve save path");
        return false;
    }

    if (isOwner && ownerSlotSaveOverride && ownerSlotSaveOverride[0] != '\0')
    {
        StringUtil::Copy(outSavePath, ownerSlotSaveOverride, static_cast<u32>(outSavePathSize));
    }

    if (!isOwner && outSavePath[0] != '\0')
    {
        ensureParentDirs(outSavePath);
    }

    AuraLaunchState state{};
    if (isOwner && (!uid8 || uid8[0] == '\0'))
        StringUtil::Copy(state.uid8, "owner001", sizeof(state.uid8));
    else
        aura_sanitize_uid8(uid8, state.uid8);

    StringUtil::Copy(state.romPath, romPath, sizeof(state.romPath));
    aura_sanitize_gamecode4(gameCode4, state.gameCode);
    StringUtil::Copy(state.savePath, outSavePath, sizeof(state.savePath));
    StringUtil::Copy(state.loaderId, "rasalopa", sizeof(state.loaderId));
    state.launchedAtUtc = 0;
    state.valid = true;

    if (!SaveAuraLaunchStateAtomic(state))
    {
        if (outError && outErrorSize > 0)
            mini_snprintf(outError, outErrorSize, "Failed to persist launch state");
        return false;
    }

    if (outError && outErrorSize > 0)
        outError[0] = '\0';
    return true;
}
