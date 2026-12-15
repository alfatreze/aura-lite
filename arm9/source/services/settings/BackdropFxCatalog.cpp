#include "common.h"
#include <memory>
#include <vector>
#include "core/mini-printf.h"
#include "fat/Directory.h"
#include "fat/File.h"
#include "BackdropFxCatalog.h"

namespace
{
    void ScanEffectsDir(const char* rootDir, std::vector<DsBackdropFxPack>& out)
    {
        Directory dir;
        if (dir.Open(rootDir) != FR_OK)
            return;

        FILINFO fi{};
        while (out.size() < 16 && dir.Read(&fi) == FR_OK && fi.fname[0] != 0)
        {
            if ((fi.fattrib & AM_DIR) == 0 || fi.fname[0] == '.')
                continue;

            char jsonPath[192];
            mini_snprintf(jsonPath, sizeof(jsonPath), "%s/%s/effect.json", rootDir, fi.fname);
            const auto file = std::make_unique<File>();
            if (file->Open(jsonPath, FA_READ | FA_OPEN_EXISTING) != FR_OK)
                continue;

            u32 sz = file->GetSize();
            if (sz == 0 || sz > 16384)
                continue;

            std::unique_ptr<char[]> buf(new char[sz + 1]);
            u32 bytesRead = 0;
            if (file->Read(buf.get(), sz, bytesRead) != FR_OK || bytesRead == 0)
                continue;
            buf[bytesRead] = '\0';

            DsBackdropFxPack pack;
            if (!ParseDsBackdropEffectJson(buf.get(), bytesRead, pack))
                continue;

            bool replaced = false;
            for (auto& existing : out)
            {
                if (strcasecmp(existing.id.GetString(), pack.id.GetString()) == 0)
                {
                    existing = pack;
                    replaced = true;
                    break;
                }
            }
            if (!replaced)
                out.push_back(pack);
        }
    }
}

std::vector<DsBackdropFxPack> ScanDsBackdropEffects()
{
    std::vector<DsBackdropFxPack> out;
    ScanEffectsDir("/_pico/effects", out);
    ScanEffectsDir("/_aura/effects", out);
    return out;
}
