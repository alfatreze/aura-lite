#include "test_framework.h"
#include "host_fs.h"
#include "services/loader/LoaderCaps.h"
#include "fat/File.h"
#include "services/settings/JsonAppSettingsService.h"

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
