#include "common.h"
#include <algorithm>
#include <memory>
#include <string>
#include <string.h>
#include <strings.h>
#include <vector>
#include "BackdropFxCatalog.h"

#if defined(__NDS__)
#include "core/mini-printf.h"
#include "fat/Directory.h"
#include "fat/File.h"
#else
// Avoid typedef DIR collision with tests/shims/fat/ff.h when pulling POSIX <dirent.h>.
#define DIR HostPosixDir
#include <dirent.h>
#undef DIR
#include <stdio.h>
#include <sys/stat.h>
#include "host_fs.h"
#endif

namespace
{
    constexpr size_t MAX_CATALOG_PACKS = 16;
    constexpr size_t MAX_EFFECT_JSON_BYTES = 16384;

    bool ShouldSkipEffectDir(const char* name)
    {
        if (!name || name[0] == '\0')
            return true;
        // Skip ".", "..", ".staging", and any hidden dot-prefixed entries.
        if (name[0] == '.')
            return true;
        const size_t len = strlen(name);
        if (len >= 4 && strcasecmp(name + len - 4, ".bak") == 0)
            return true;
        return false;
    }

    void MergePackIntoCatalog(std::vector<DsBackdropFxPack>& out, const DsBackdropFxPack& pack)
    {
        for (auto& existing : out)
        {
            if (strcasecmp(existing.id.GetString(), pack.id.GetString()) == 0)
            {
                existing = pack;
                return;
            }
        }
        if (out.size() < MAX_CATALOG_PACKS)
            out.push_back(pack);
    }

    DsBackdropFxPack MakeBuiltInPack(
        const char* id,
        const char* name,
        const char* dsFallback,
        AppSettings::DsBackdropFxMode mode,
        u16 particleCount,
        u16 ribbonCount,
        u16 ribbonSegments)
    {
        DsBackdropFxPack pack;
        pack.id = id;
        pack.name = name;
        pack.dsFallback = dsFallback;
        pack.mode = mode;
        pack.particleCount = particleCount;
        pack.ribbonCount = ribbonCount;
        pack.ribbonSegments = ribbonSegments;
        pack.supportsDs = true;
        return pack;
    }

    void SeedBuiltInPacks(std::vector<DsBackdropFxPack>& out)
    {
        out.clear();
        out.reserve(MAX_CATALOG_PACKS);
        out.push_back(MakeBuiltInPack(
            "sakura-drift", "Sakura Drift", "sakura-drift",
            AppSettings::DsBackdropFxMode::SakuraDrift, 12, 0, 16));
        out.push_back(MakeBuiltInPack(
            "silk-wave", "Silk Wave", "sakura-drift",
            AppSettings::DsBackdropFxMode::SilkWave, 0, 2, 16));
        out.push_back(MakeBuiltInPack(
            "starlight-bokeh", "Starlight Bokeh", "sakura-drift",
            AppSettings::DsBackdropFxMode::StarlightBokeh, 8, 0, 16));
        out.push_back(MakeBuiltInPack(
            "calm", "Calm", "calm",
            AppSettings::DsBackdropFxMode::Calm, 0, 0, 16));
    }

    void ScanEffectsDir(const char* rootDir, std::vector<DsBackdropFxPack>& out)
    {
        if (!rootDir || rootDir[0] == '\0')
            return;

#if defined(__NDS__)
        Directory dir;
        if (dir.Open(rootDir) != FR_OK)
            return;

        FILINFO fi{};
        while (dir.Read(&fi) == FR_OK && fi.fname[0] != 0)
        {
            if ((fi.fattrib & AM_DIR) == 0 || ShouldSkipEffectDir(fi.fname))
                continue;

            char jsonPath[192];
            mini_snprintf(jsonPath, sizeof(jsonPath), "%s/%s/effect.json", rootDir, fi.fname);
            const auto file = std::make_unique<File>();
            if (file->Open(jsonPath, FA_READ | FA_OPEN_EXISTING) != FR_OK)
                continue;

            u32 sz = file->GetSize();
            if (sz == 0 || sz > MAX_EFFECT_JSON_BYTES)
                continue;

            std::unique_ptr<char[]> buf(new char[sz + 1]);
            u32 bytesRead = 0;
            if (file->Read(buf.get(), sz, bytesRead) != FR_OK || bytesRead == 0)
                continue;
            buf[bytesRead] = '\0';

            DsBackdropFxPack pack;
            if (!ParseDsBackdropEffectJson(buf.get(), bytesRead, pack))
                continue;

            MergePackIntoCatalog(out, pack);
        }
#else
        const std::string hostRoot = HostFs::ResolvePath(rootDir);
        HostPosixDir* dir = opendir(hostRoot.c_str());
        if (!dir)
            return;

        std::vector<std::string> dirNames;
        struct dirent* ent = nullptr;
        while ((ent = readdir(dir)) != nullptr)
        {
            if (ShouldSkipEffectDir(ent->d_name))
                continue;

            const std::string subPath = hostRoot + "/" + ent->d_name;
            struct stat st{};
            if (stat(subPath.c_str(), &st) != 0 || !S_ISDIR(st.st_mode))
                continue;

            dirNames.emplace_back(ent->d_name);
        }
        closedir(dir);

        std::sort(dirNames.begin(), dirNames.end());

        for (const std::string& dirName : dirNames)
        {
            const std::string jsonPath = hostRoot + "/" + dirName + "/effect.json";
            struct stat jst{};
            if (stat(jsonPath.c_str(), &jst) != 0 || !S_ISREG(jst.st_mode))
                continue;
            if (jst.st_size <= 0 || static_cast<size_t>(jst.st_size) > MAX_EFFECT_JSON_BYTES)
                continue;

            const size_t sz = static_cast<size_t>(jst.st_size);
            FILE* fp = fopen(jsonPath.c_str(), "rb");
            if (!fp)
                continue;

            std::unique_ptr<char[]> buf(new char[sz + 1]);
            const size_t bytesRead = fread(buf.get(), 1, sz, fp);
            fclose(fp);
            if (bytesRead == 0)
                continue;
            buf[bytesRead] = '\0';

            DsBackdropFxPack pack;
            if (!ParseDsBackdropEffectJson(buf.get(), bytesRead, pack))
                continue;

            MergePackIntoCatalog(out, pack);
        }
#endif
    }

    std::vector<DsBackdropFxPack>& MutableCatalogStorage()
    {
        static std::vector<DsBackdropFxPack> sCatalog;
        static bool sSeeded = false;
        if (!sSeeded)
        {
            SeedBuiltInPacks(sCatalog);
            sSeeded = true;
        }
        return sCatalog;
    }

    const DsBackdropFxPack* FindCatalogById(const std::vector<DsBackdropFxPack>& catalog, const char* id)
    {
        if (!id || id[0] == '\0')
            return nullptr;
        for (const auto& pack : catalog)
        {
            if (strcasecmp(pack.id.GetString(), id) == 0)
                return &pack;
        }
        return nullptr;
    }

    const DsBackdropFxPack* FindDsPackByMode(
        const std::vector<DsBackdropFxPack>& catalog,
        AppSettings::DsBackdropFxMode mode)
    {
        for (const auto& pack : catalog)
        {
            if (pack.supportsDs && pack.mode == mode)
                return &pack;
        }
        return nullptr;
    }

    const DsBackdropFxPack* ResolveCatalogEntry(const char* rawId, bool reduceMotion)
    {
        const auto& catalog = GetDsBackdropFxCatalog();
        if (reduceMotion)
        {
            if (const DsBackdropFxPack* calm = FindCatalogById(catalog, "calm"))
                return calm;
            return FindDsPackByMode(catalog, AppSettings::DsBackdropFxMode::Calm);
        }

        if (!rawId || rawId[0] == '\0')
        {
            if (const DsBackdropFxPack* def = FindCatalogById(catalog, "sakura-drift"))
                return def;
            return FindDsPackByMode(catalog, AppSettings::DsBackdropFxMode::SakuraDrift);
        }

        if (const DsBackdropFxPack* matched = FindCatalogById(catalog, rawId))
        {
            if (matched->supportsDs)
                return matched;

            // Single-hop fallback resolution for 3DS-only packs (no recursion).
            if (const DsBackdropFxPack* fb = FindCatalogById(catalog, matched->dsFallback.GetString()))
            {
                if (fb->supportsDs)
                    return fb;
            }
            const auto fbMode = AppSettings::ResolveDsBackdropFx(matched->dsFallback.GetString(), false);
            if (const DsBackdropFxPack* byMode = FindDsPackByMode(catalog, fbMode))
                return byMode;
            return FindDsPackByMode(catalog, AppSettings::DsBackdropFxMode::SakuraDrift);
        }

        const auto fallbackMode = AppSettings::ResolveDsBackdropFx(rawId, false);
        if (const DsBackdropFxPack* byMode = FindDsPackByMode(catalog, fallbackMode))
            return byMode;
        return FindDsPackByMode(catalog, AppSettings::DsBackdropFxMode::SakuraDrift);
    }
}

std::vector<DsBackdropFxPack> ScanDsBackdropEffects()
{
    std::vector<DsBackdropFxPack> out;
    ScanEffectsDir("/_pico/effects", out);
    ScanEffectsDir("/_aura/effects", out);
    return out;
}

void RefreshDsBackdropFxCatalog(const char* picoRoot, const char* auraRoot)
{
    auto& catalog = MutableCatalogStorage();
    SeedBuiltInPacks(catalog);
    ScanEffectsDir(picoRoot, catalog);
    ScanEffectsDir(auraRoot, catalog);
}

const std::vector<DsBackdropFxPack>& GetDsBackdropFxCatalog()
{
    return MutableCatalogStorage();
}

AppSettings::DsBackdropFxMode ResolveDsBackdropFxFromCatalog(
    const char* rawId,
    bool reduceMotion,
    DsBackdropFxPack* outMatched)
{
    if (reduceMotion)
    {
        const DsBackdropFxPack* calm = ResolveCatalogEntry(rawId, true);
        if (outMatched)
        {
            if (calm)
            {
                *outMatched = *calm;
            }
            else
            {
                *outMatched = MakeBuiltInPack(
                    "calm", "Calm", "calm",
                    AppSettings::DsBackdropFxMode::Calm, 0, 0, 16);
            }
        }
        return AppSettings::DsBackdropFxMode::Calm;
    }

    if (const DsBackdropFxPack* resolved = ResolveCatalogEntry(rawId, false))
    {
        if (outMatched)
            *outMatched = *resolved;
        return resolved->mode;
    }

    const auto fallbackMode = AppSettings::ResolveDsBackdropFx(rawId, false);
    if (outMatched)
    {
        *outMatched = MakeBuiltInPack(
            AppSettings::DsBackdropFxId(fallbackMode),
            AppSettings::DsBackdropFxLabel(fallbackMode),
            "sakura-drift",
            fallbackMode, 12, 0, 16);
    }
    return fallbackMode;
}

const char* GetDsBackdropFxDisplayName(const char* rawId, bool reduceMotion)
{
    if (reduceMotion)
    {
        if (const DsBackdropFxPack* calm = ResolveCatalogEntry(rawId, true))
            return calm->name.GetString();
        return "Calm";
    }
    if (const DsBackdropFxPack* resolved = ResolveCatalogEntry(rawId, false))
        return resolved->name.GetString();
    return "Sakura Drift";
}
