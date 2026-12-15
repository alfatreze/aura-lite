#include "common.h"
#include "LoaderCaps.h"
#include "core/mini-printf.h"
#include "fat/File.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

namespace
{
    void ensureDirIfMissing(const char* dir)
    {
        FILINFO st{};
        if (f_stat(dir, &st) != FR_OK)
            f_mkdir(dir);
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
        char tmpPath[260]{};
        mini_snprintf(tmpPath, sizeof(tmpPath), "%s.tmp", dstPath);
        {
            File f;
            if (f.Open(tmpPath, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
                return false;
            u32 wrote = 0;
            if (f.Write(data, len, wrote) != FR_OK || wrote != len)
            {
                f.Close();
                f_unlink(tmpPath);
                return false;
            }
            f.Sync();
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
    if (!gameCode || gameCode[0] == 0)
        return false;

    ensureDirIfMissing("/_aura");
    static constexpr const char* kPlaytimePath = "/_aura/playtime.txt";

    struct Entry
    {
        std::string code;
        u32 minutes;
    };
    std::vector<Entry> rows;

    {
        File f;
        if (f.Open(kPlaytimePath, FA_READ | FA_OPEN_EXISTING) == FR_OK)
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

    return atomicWriteFatString(kPlaytimePath, out.data(), static_cast<u32>(out.size()));
}

u32 LoadRasalopaPlaytimeTotal(const char* gameCode)
{
    if (!gameCode || gameCode[0] == 0)
        return 0;

    File f;
    if (f.Open("/_aura/playtime.txt", FA_READ | FA_OPEN_EXISTING) != FR_OK)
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
