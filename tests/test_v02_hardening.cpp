#include "test_framework.h"
#include "host_fs.h"
#include "services/loader/LoaderCaps.h"
#include "fat/File.h"
#include "services/settings/JsonAppSettingsService.h"
#include "services/settings/BackdropFxCatalog.h"
#include "aura/aura_hotkeys.h"
#include "aura/aura_launch_state.h"
#include "aura/aura_resolve_save.h"
#include "aura/pico_loader_header.h"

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

TEST_CASE(AuraLiteV02, PlayframesAndLaunchJsonConsumptionCreditsExactUid8)
{
    f_unlink("/_aura/state/launch.json");
    f_unlink("/_aura/p/kid00002/playtime.txt");
    f_unlink("/_aura/p/other003/playtime.txt");

    // 1. Validate aura_parse_playframes_arg parsing rules
    uint32_t parsedFrames = 999;
    const char* argvInvalid[] = { "sd:/LAUNCHER.nds", "playframes=notnum" };
    EXPECT_FALSE(aura_parse_playframes_arg(2, argvInvalid, &parsedFrames));

    const char* argvAbsent[] = { "sd:/LAUNCHER.nds" };
    EXPECT_FALSE(aura_parse_playframes_arg(1, argvAbsent, &parsedFrames));

    // 2. Stage launch.json for secondary profile "kid00002" playing PKMN, return with sub-minute playframes=180 -> 1 min
    AuraLaunchState launch{};
    snprintf(launch.uid8, sizeof(launch.uid8), "%s", "kid00002");
    snprintf(launch.romPath, sizeof(launch.romPath), "%s", "/roms/nds/Pokemon Platinum.nds");
    snprintf(launch.gameCode, sizeof(launch.gameCode), "%s", "CPUE");
    snprintf(launch.savePath, sizeof(launch.savePath), "%s", "/_aura/p/kid00002/nds/CPUE_42.sav");
    snprintf(launch.loaderId, sizeof(launch.loaderId), "%s", "rasalopa");
    launch.launchedAtUtc = 1700000000ULL;
    launch.valid = true;

    EXPECT_TRUE(SaveAuraLaunchStateAtomic(launch));
    FILINFO stLaunch{};
    EXPECT_EQ(f_stat("/_aura/state/launch.json", &stLaunch), FR_OK);

    const char* argvShort[] = { "sd:/LAUNCHER.nds", "playframes=180" };
    AuraLaunchState consumed{};
    EXPECT_TRUE(ProcessBootPlaytimeReturn(2, argvShort, &consumed));
    EXPECT_TRUE(consumed.valid);
    EXPECT_STREQ(consumed.uid8, "kid00002");
    EXPECT_STREQ(consumed.gameCode, "CPUE");
    // launch.json must be consumed (deleted) so stale state cannot be re-credited
    EXPECT_NE(f_stat("/_aura/state/launch.json", &stLaunch), FR_OK);
    // Exact launching uid8 credited 1 min; owner and unrelated profiles remain at 0
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("kid00002", "CPUE"), 1u);
    EXPECT_EQ(LoadRasalopaPlaytimeTotal("CPUE"), 0u);
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("other003", "CPUE"), 0u);

    // 3. Second session for kid00002 with 7200 frames (2 min) -> accumulates to 3 min
    EXPECT_TRUE(SaveAuraLaunchStateAtomic(launch));
    const char* argvTwoMin[] = { "sd:/LAUNCHER.nds", "playframes=7200" };
    EXPECT_TRUE(ProcessBootPlaytimeReturn(2, argvTwoMin, &consumed));
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("kid00002", "CPUE"), 3u);
    EXPECT_EQ(LoadRasalopaPlaytimeTotal("CPUE"), 0u);

    // 4. Owner launch credits owner /_aura/playtime.txt without touching kid00002
    snprintf(launch.uid8, sizeof(launch.uid8), "%s", "owner001");
    snprintf(launch.gameCode, sizeof(launch.gameCode), "%s", "YQUE");
    EXPECT_TRUE(SaveAuraLaunchStateAtomic(launch));
    u32 ownerBefore = LoadRasalopaPlaytimeTotal("YQUE");
    const char* argvOneMin[] = { "sd:/LAUNCHER.nds", "playframes=3600" };
    EXPECT_TRUE(ProcessBootPlaytimeReturn(2, argvOneMin, &consumed));
    EXPECT_STREQ(consumed.uid8, "owner001");
    EXPECT_EQ(LoadRasalopaPlaytimeTotal("YQUE"), ownerBefore + 1u);
    EXPECT_EQ(LoadRasalopaPlaytimeTotalForProfile("kid00002", "YQUE"), 0u);
}

TEST_CASE(AuraLiteV02, AuraResolveSaveAndLaunchPrepIntegration)
{
    f_unlink("/_aura/state/launch.json");

    char savePath[256]{};
    // 1. Owner keeps empty savePath so .sav stays beside the ROM
    EXPECT_TRUE(aura_resolve_save(true, "owner001", "AENE", "/roms/nds/Electroplankton.nds", savePath, sizeof(savePath)));
    EXPECT_STREQ(savePath, "");

    // 2. Secondary profile resolves deterministic pure-ASCII /_aura/p/<uid8>/nds/<CODE4>_<crc8>.sav
    char savePathSd[256]{};
    char savePathFat[256]{};
    EXPECT_TRUE(aura_resolve_save(false, "Maya_02!", "aene01", "sd:/roms/nds/Electroplankton.nds", savePathSd, sizeof(savePathSd)));
    EXPECT_TRUE(aura_resolve_save(false, "maya02", "AENE", "fat:/roms\\nds\\Electroplankton.nds", savePathFat, sizeof(savePathFat)));
    EXPECT_STREQ(savePathSd, savePathFat);
    EXPECT_TRUE(strncmp(savePathSd, "/_aura/p/maya02/nds/AENE_", 25) == 0);
    EXPECT_TRUE(strstr(savePathSd, ".sav") != nullptr);

    // 3. Hotkey validation blocks SDK soft-reset & slipperstree RTS collisions before writing launch.json
    char err[96]{};
    EXPECT_FALSE(PreparePicoLoaderNdsLaunch(
        "maya02", false, "/roms/nds/Electroplankton.nds", "AENE", nullptr,
        AURA_KEY_SDK_SOFT_RESET, 0, 0, savePath, sizeof(savePath), err, sizeof(err)));
    FILINFO st{};
    EXPECT_NE(f_stat("/_aura/state/launch.json", &st), FR_OK);

    EXPECT_FALSE(PreparePicoLoaderNdsLaunch(
        "maya02", false, "/roms/nds/Electroplankton.nds", "AENE", nullptr,
        AURA_KEY_SLIPPERSTREE_RTS_A, 0, 0, savePath, sizeof(savePath), err, sizeof(err)));
    EXPECT_NE(f_stat("/_aura/state/launch.json", &st), FR_OK);

    // 4. Valid secondary-profile NDS launch prepares dirs, resolves ASCII savePath, and writes launch.json
    EXPECT_TRUE(PreparePicoLoaderNdsLaunch(
        "Maya_02!", false, "/roms/nds/Electroplankton.nds", "aene", nullptr,
        AURA_DEFAULT_QUICK_RETURN, 0, 0, savePath, sizeof(savePath), err, sizeof(err)));
    EXPECT_STREQ(savePath, savePathSd);
    EXPECT_EQ(f_stat("/_aura/p/maya02/nds", &st), FR_OK);
    EXPECT_TRUE((st.fattrib & AM_DIR) != 0);

    AuraLaunchState loaded{};
    EXPECT_TRUE(LoadAndConsumeAuraLaunchState(loaded));
    EXPECT_TRUE(loaded.valid);
    EXPECT_STREQ(loaded.uid8, "maya02");
    EXPECT_STREQ(loaded.gameCode, "AENE");
    EXPECT_STREQ(loaded.savePath, savePathSd);
    EXPECT_STREQ(loaded.romPath, "/roms/nds/Electroplankton.nds");
}

TEST_CASE(AuraLiteV02, PicoLoaderExtendedHeaderBoundaryGuards)
{
    // 1. Legacy v3 header without PLE1 magic: neither v4.gameLanguage nor enhanced PLE1 may be modified
    pload_header7_t hdr{};
    hdr.entryPoint = 0x06000420u;
    hdr.apiVersion = 3;
    hdr.v4.gameLanguage = 0xAAu;
    hdr.enhanced.magic = 0xDEADBEEFu;
    hdr.enhanced.flags = 0x12345678u;
    hdr.enhanced.exitComboKeys = 0xBEEFu;

    EXPECT_FALSE(pload_has_safe_enhanced_block(&hdr));
    EXPECT_FALSE(pload_apply_extended_header(&hdr, 2, true, PLOAD_ENHANCED_FLAG_QUICK_RETURN, AURA_DEFAULT_QUICK_RETURN));
    EXPECT_EQ(hdr.v4.gameLanguage, 0xAAu);
    EXPECT_EQ(hdr.enhanced.flags, 0x12345678u);
    EXPECT_EQ(hdr.enhanced.exitComboKeys, 0xBEEFu);

    // 2. apiVersion == 4 with PLE1 magic BUT unsafe entryPoint (< 0x48C): v4 set, PLE1 untouched
    memset(&hdr, 0, sizeof(hdr));
    hdr.apiVersion = 4;
    hdr.entryPoint = 0x06000488u; // < offsetof(enhanced) + sizeof(pload_enhanced_t) = 0x48C
    hdr.v4.gameLanguage = 0x77u;
    hdr.enhanced.magic = PLOAD_ENHANCED_MAGIC;
    hdr.enhanced.flags = 0xCAFEBABEu;
    hdr.enhanced.exitComboKeys = 0x1111u;

    EXPECT_FALSE(pload_has_safe_enhanced_block(&hdr));
    EXPECT_TRUE(pload_apply_extended_header(&hdr, 5, true, PLOAD_ENHANCED_FLAG_QUICK_RETURN, AURA_DEFAULT_QUICK_RETURN));
    EXPECT_EQ(hdr.v4.gameLanguage, 5u);
    EXPECT_EQ(hdr.enhanced.flags, 0xCAFEBABEu);
    EXPECT_EQ(hdr.enhanced.exitComboKeys, 0x1111u);

    // 3. apiVersion == 4 with PLE1 magic AND safe entryPoint (>= 0x48C) and setLanguage=false:
    //    v4.gameLanguage stays untouched while PLE1 flags + exitComboKeys are updated
    hdr.entryPoint = 0x0600048Cu;
    hdr.v4.gameLanguage = 0x55u;
    EXPECT_TRUE(pload_has_safe_enhanced_block(&hdr));
    EXPECT_TRUE(pload_apply_extended_header(&hdr, 1, false, PLOAD_ENHANCED_FLAG_QUICK_RETURN, AURA_DEFAULT_QUICK_RETURN));
    EXPECT_EQ(hdr.v4.gameLanguage, 0x55u);
    EXPECT_EQ(hdr.enhanced.flags, PLOAD_ENHANCED_FLAG_QUICK_RETURN);
    EXPECT_EQ(hdr.enhanced.exitComboKeys, AURA_DEFAULT_QUICK_RETURN);
}
