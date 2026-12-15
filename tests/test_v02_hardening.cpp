#include "test_framework.h"
#include "host_fs.h"
#include "services/loader/LoaderCaps.h"
#include "fat/File.h"
#include "services/settings/JsonAppSettingsService.h"
#include "services/settings/BackdropFxCatalog.h"

#include <cstdio>
#include <string.h>

TEST_CASE(AuraLiteV02, LegacyPicoToAuraSettingsMigrationAndNoTmp)
{
    f_mkdir("/_pico");
    {
        JsonAppSettingsService legacy("/_pico/settings.json");
        legacy.GetAppSettings().theme = "cyber-berry";
        legacy.GetAppSettings().darkModeOverride = 1;
        legacy.GetAppSettings().favorites.push_back("/roms/nds/Chrono Trigger.nds");
        legacy.Save();
    }

    // Remove /_aura if present to test clean migration onto fresh /_aura folder
    f_unlink("/_aura/settings.json");
    JsonAppSettingsService migrated("/_aura/settings.json");
    EXPECT_TRUE(strcmp(migrated.GetAppSettings().theme.GetString(), "cyber-berry") == 0);
    EXPECT_TRUE(migrated.GetAppSettings().darkModeOverride == 1);
    EXPECT_TRUE(migrated.GetAppSettings().favorites.size() == 1);

    FILINFO stAura{};
    FILINFO stTmp{};
    EXPECT_TRUE(f_stat("/_aura/settings.json", &stAura) == FR_OK && stAura.fsize > 0);
    EXPECT_TRUE(f_stat("/_aura/settings.json.tmp", &stTmp) != FR_OK);
}

TEST_CASE(AuraLiteV02, LoaderCapsAndSafeNdsBootstrapBackup)
{
    auto capsPico = DetectLoaderCaps(false, true, true);
    EXPECT_TRUE(capsPico.backend == LoaderBackend::PicoLoader);
    EXPECT_TRUE(!capsPico.supportsWidescreen);

    auto capsNdsBs = DetectLoaderCaps(true, false, true);
    EXPECT_TRUE(capsNdsBs.backend == LoaderBackend::NdsBootstrap3dsSd);
    EXPECT_TRUE(capsNdsBs.supportsWidescreen);

    // Seed pre-existing global /_nds/nds-bootstrap.ini and confirm backup before overwrite
    f_mkdir("/_nds");
    {
        File f;
        EXPECT_TRUE(f.Open("/_nds/nds-bootstrap.ini", FA_WRITE | FA_CREATE_ALWAYS) == FR_OK);
        const char* orig = "ORIGINAL_TWILIGHT=1\n";
        u32 wrote = 0;
        EXPECT_TRUE(f.Write(orig, static_cast<u32>(strlen(orig)), wrote) == FR_OK);
    }

    EXPECT_TRUE(PrepareNdsBootstrapLaunchSafe("/roms/nds/Electroplankton.nds", "/_aura/saves/Electro.sav", true));

    FILINFO bakInfo{};
    EXPECT_TRUE(f_stat("/_aura/backups/nds-bootstrap.ini.bak", &bakInfo) == FR_OK && bakInfo.fsize > 0);

    File bakRead;
    EXPECT_TRUE(bakRead.Open("/_aura/backups/nds-bootstrap.ini.bak", FA_READ | FA_OPEN_EXISTING) == FR_OK);
    char bakBuf[64]{};
    EXPECT_TRUE(bakRead.ReadExact(bakBuf, static_cast<u32>(strlen("ORIGINAL_TWILIGHT=1\n"))));
    EXPECT_TRUE(strcmp(bakBuf, "ORIGINAL_TWILIGHT=1\n") == 0);
}

TEST_CASE(AuraLiteV02, RasalopaPlaytimeAccumulation)
{
    EXPECT_TRUE(LoadRasalopaPlaytimeTotal("AENE") == 0);
    EXPECT_TRUE(RecordRasalopaPlaytimeSession("AENE", 25));
    EXPECT_TRUE(RecordRasalopaPlaytimeSession("AENE", 15));
    EXPECT_TRUE(RecordRasalopaPlaytimeSession("YQUE", 90));
    EXPECT_TRUE(LoadRasalopaPlaytimeTotal("AENE") == 40);
    EXPECT_TRUE(LoadRasalopaPlaytimeTotal("YQUE") == 90);
}

TEST_CASE(AuraLiteV02, AutoDayNightRtcThemeResolution)
{
    AppSettings st;
    st.theme = "cyber-berry";
    EXPECT_TRUE(strcmp(st.ResolveActiveThemeForHour(11), "cyber-berry") == 0);

    st.autoDayNight = true;
    st.dayTheme = "sakura-light";
    st.nightTheme = "midnight-ocean";
    st.dayStartHour = 7;
    st.nightStartHour = 19;
    EXPECT_TRUE(strcmp(st.ResolveActiveThemeForHour(12), "sakura-light") == 0);
    EXPECT_TRUE(strcmp(st.ResolveActiveThemeForHour(22), "midnight-ocean") == 0);
    EXPECT_TRUE(strcmp(st.ResolveActiveThemeForHour(4), "midnight-ocean") == 0);

    {
        JsonAppSettingsService svc("/_aura/daynight_test.json");
        svc.GetAppSettings().autoDayNight = true;
        svc.GetAppSettings().dayTheme = "matcha-cream";
        svc.GetAppSettings().nightTheme = "sakura";
        svc.Save();
    }
    JsonAppSettingsService reloaded("/_aura/daynight_test.json");
    EXPECT_TRUE(reloaded.GetAppSettings().autoDayNight);
    EXPECT_TRUE(strcmp(reloaded.GetAppSettings().dayTheme.GetString(), "matcha-cream") == 0);
    EXPECT_TRUE(strcmp(reloaded.GetAppSettings().ResolveActiveThemeForHour(9), "matcha-cream") == 0);
}

TEST_CASE(AuraLiteV02, DsBackdropFxResolutionAndDropInParsing)
{
    // 1. 3DS-only IDs gracefully fall back to SakuraDrift on DS; Reduce Motion -> Calm
    EXPECT_TRUE(AppSettings::ResolveDsBackdropFx("prism-rays", false) == AppSettings::DsBackdropFxMode::SakuraDrift);
    EXPECT_TRUE(AppSettings::ResolveDsBackdropFx("aurora-mesh", false) == AppSettings::DsBackdropFxMode::SakuraDrift);
    EXPECT_TRUE(AppSettings::ResolveDsBackdropFx("silk-wave", false) == AppSettings::DsBackdropFxMode::SilkWave);
    EXPECT_TRUE(AppSettings::ResolveDsBackdropFx("starlight-bokeh", false) == AppSettings::DsBackdropFxMode::StarlightBokeh);
    EXPECT_TRUE(AppSettings::ResolveDsBackdropFx("silk-wave", true) == AppSettings::DsBackdropFxMode::Calm);

    // 2. Parse a custom Silk Wave pack with oversized DS caps & 3DS-only layers safely skipped
    const char* silkJson = R"({
      "schemaVersion": 1,
      "id": "silk-wave",
      "name": "Silk Wave",
      "targets": ["n3ds", "o3ds", "ds"],
      "dsFallback": "sakura-drift",
      "layers": [
        { "kind": "case_refraction", "tiers": { "n3ds": { "count": 5 } } },
        { "kind": "ribbons", "opacity": 0.07, "crestOpacity": 0.20,
          "tiers": { "ds": { "count": 9, "secondary": 99 } } }
      ]
    })";
    DsBackdropFxPack silkPack;
    EXPECT_TRUE(ParseDsBackdropEffectJson(silkJson, strlen(silkJson), silkPack));
    EXPECT_TRUE(silkPack.supportsDs);
    EXPECT_TRUE(silkPack.mode == AppSettings::DsBackdropFxMode::SilkWave);
    EXPECT_TRUE(silkPack.ribbonCount <= 2 && silkPack.ribbonSegments <= 20);

    // 3. Parse a 3DS-only pack -> resolves to dsFallback
    const char* prismJson = R"({
      "schemaVersion": 1,
      "id": "prism-rays",
      "name": "Prism Rays",
      "targets": ["n3ds", "o3ds"],
      "dsFallback": "sakura-drift",
      "layers": [
        { "kind": "gradient" },
        { "kind": "case_refraction", "tiers": { "n3ds": { "count": 5 } } }
      ]
    })";
    DsBackdropFxPack prismPack;
    EXPECT_TRUE(ParseDsBackdropEffectJson(prismJson, strlen(prismJson), prismPack));
    EXPECT_TRUE(!prismPack.supportsDs);
    EXPECT_TRUE(prismPack.mode == AppSettings::DsBackdropFxMode::SakuraDrift);

    // 4. Settings serialization round-trip preserves backdropFxId & reducedMotion
    {
        JsonAppSettingsService svc("/_aura/fx_settings.json");
        svc.GetAppSettings().backdropFxId = "starlight-bokeh";
        svc.GetAppSettings().reducedMotion = true;
        svc.Save();
    }
    JsonAppSettingsService reloaded("/_aura/fx_settings.json");
    EXPECT_TRUE(strcmp(reloaded.GetAppSettings().backdropFxId.GetString(), "starlight-bokeh") == 0);
    EXPECT_TRUE(reloaded.GetAppSettings().reducedMotion);

    // 5. SD scanner picks up /_pico/effects & /_aura/effects overrides
    f_mkdir("/_aura");
    f_mkdir("/_aura/effects");
    f_mkdir("/_aura/effects/silk-wave");
    {
        File f;
        EXPECT_TRUE(f.Open("/_aura/effects/silk-wave/effect.json", FA_WRITE | FA_CREATE_ALWAYS) == FR_OK);
        u32 w = 0;
        EXPECT_TRUE(f.Write(silkJson, static_cast<u32>(strlen(silkJson)), w) == FR_OK);
    }
    auto scanned = ScanDsBackdropEffects();
    EXPECT_TRUE(scanned.size() == 1 && strcmp(scanned[0].id.GetString(), "silk-wave") == 0);
}
