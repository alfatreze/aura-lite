#include "test_framework.h"
#include "host_fs.h"
#include "services/settings/AppSettings.h"
#include "services/settings/JsonAppSettingsSerializer.h"
#include "services/settings/JsonAppSettingsService.h"
#include "core/StringUtil.h"
#include "fat/File.h"
#include <string>

static std::string readHostFileString(const char* dsPath)
{
    File f;
    if (f.Open(dsPath, FA_READ) != FR_OK)
        return "";
    u32 sz = f.GetSize();
    std::string out(sz, '\0');
    u32 readBytes = 0;
    f.Read(out.data(), sz, readBytes);
    out.resize(readBytes);
    return out;
}

TEST_CASE(SettingsAndMetadata, JsonRoundTripAllSakuraAnd3dsFields)
{
    f_mkdir("/_pico");
    AppSettings settings;
    settings.language = "english";
    settings.theme = "sakura-light";
    settings.lastUsedFilePath = "/roms/nds/Electroplankton (USA).nds";
    settings.romBrowserDisplaySettings.layout = RomBrowserLayout::CoverFlow;
    settings.romBrowserDisplaySettings.sortMode = RomBrowserSortMode::MostPlayed;
    settings.accentPreset = 3;
    settings.darkModeOverride = 2;
    settings.petalDensity = 1;
    settings.gridRows = 2;
    settings.themeShuffleMode = 1;
    settings.giftWrapMode = true;
    settings.uiSoundsEnabled = false;
    settings.bgmEnabled = false;
    settings.cleanFilenames = false;
    settings.showCalendar = false;
    settings.kioskMode = true;
    settings.favorites.push_back("/roms/nds/Electroplankton (USA).nds");
    settings.recentFiles.push_back("/roms/nds/Nervous Brickdown (USA).nds");
    settings.hiddenPaths.push_back("/roms/nds/Hidden.nds");
    settings.RecordDailyLaunch(AppSettings::PackDate(2026, 12, 15));

    auto& meta = settings.GetOrCreateGameMeta("/roms/nds/Electroplankton (USA).nds");
    meta.playCount = 12;
    meta.saveSlot = 2;
    meta.cheatsEnabled = false;
    meta.unwrapped = true;
    meta.giftWrapped = false;
    meta.firstPlayedDate = AppSettings::PackDate(2026, 12, 1);
    meta.lastPlayedDate = AppSettings::PackDate(2026, 12, 15);

    JsonAppSettingsSerializer serializer;
    serializer.Serialize(&settings, "/_pico/settings.json");

    AppSettings loaded;
    EXPECT_TRUE(serializer.Deserialize(&loaded, "/_pico/settings.json"));
    EXPECT_STREQ(loaded.theme.GetString(), "sakura-light");
    EXPECT_STREQ(loaded.lastUsedFilePath.GetString(), "/roms/nds/Electroplankton (USA).nds");
    EXPECT_EQ(static_cast<int>(loaded.romBrowserDisplaySettings.layout), static_cast<int>(RomBrowserLayout::CoverFlow));
    EXPECT_EQ(static_cast<int>(loaded.romBrowserDisplaySettings.sortMode), static_cast<int>(RomBrowserSortMode::MostPlayed));
    EXPECT_EQ(loaded.accentPreset, 3);
    EXPECT_EQ(loaded.darkModeOverride, 2);
    EXPECT_EQ(loaded.petalDensity, 1);
    EXPECT_EQ(loaded.gridRows, 2);
    EXPECT_EQ(loaded.themeShuffleMode, 1);
    EXPECT_TRUE(loaded.giftWrapMode);
    EXPECT_FALSE(loaded.uiSoundsEnabled);
    EXPECT_FALSE(loaded.bgmEnabled);
    EXPECT_FALSE(loaded.cleanFilenames);
    EXPECT_FALSE(loaded.showCalendar);
    EXPECT_TRUE(loaded.kioskMode);
    EXPECT_EQ(loaded.favorites.size(), 1u);
    EXPECT_EQ(loaded.recentFiles.size(), 1u);
    EXPECT_EQ(loaded.hiddenPaths.size(), 1u);
    EXPECT_EQ(loaded.dailyLog.size(), 1u);

    const auto* loadedMeta = loaded.FindGameMeta("/roms/nds/Electroplankton (USA).nds");
    EXPECT_TRUE(loadedMeta != nullptr);
    if (loadedMeta)
    {
        EXPECT_EQ(loadedMeta->playCount, 12);
        EXPECT_EQ(loadedMeta->saveSlot, 2);
        EXPECT_FALSE(loadedMeta->cheatsEnabled);
        EXPECT_TRUE(loadedMeta->unwrapped);
    }
}

TEST_CASE(SettingsAndMetadata, OutOfRangePresetsClampedOnDeserialize)
{
    f_mkdir("/_pico");
    File f;
    EXPECT_EQ(f.Open("/_pico/settings_bad_range.json", FA_WRITE | FA_CREATE_ALWAYS), FR_OK);
    const char* raw = R"({"accentPreset":99,"darkModeOverride":9,"petalDensity":50,"gridRows":99,"themeShuffleMode":42})";
    u32 w = 0;
    f.Write(raw, strlen(raw), w);
    f.Close();

    AppSettings loaded;
    JsonAppSettingsSerializer serializer;
    EXPECT_TRUE(serializer.Deserialize(&loaded, "/_pico/settings_bad_range.json"));
    EXPECT_TRUE(loaded.accentPreset <= 5);
    EXPECT_TRUE(loaded.darkModeOverride <= 2);
    EXPECT_TRUE(loaded.petalDensity <= 3);
    EXPECT_TRUE(loaded.gridRows >= 1 && loaded.gridRows <= 3);
    EXPECT_TRUE(loaded.themeShuffleMode <= 2);
}

TEST_CASE(SettingsAndMetadata, GameMetaEvictionPreservesCustomizedSlotsAndRejectsEmpty)
{
    AppSettings settings;
    settings.GetOrCreateGameMeta("");
    EXPECT_TRUE(settings.FindGameMeta("") == nullptr);

    // Entry 0 has playCount=0 BUT customized saveSlot=3 (must NOT be evicted before default-flag entries!)
    auto& prized = settings.GetOrCreateGameMeta("/roms/PrizedZeroPlayCustomSlot.nds");
    prized.playCount = 0;
    prized.saveSlot = 3;

    // Fill remaining 95 slots with default-flag playCount=5..100 entries
    for (u32 i = 1; i < AppSettings::MAX_GAME_META; i++)
    {
        char buf[64];
        snprintf(buf, sizeof(buf), "/roms/Game_%03u.nds", i);
        auto& m = settings.GetOrCreateGameMeta(buf);
        m.playCount = static_cast<u16>(i + 1);
    }

    // Adding a 97th entry must evict Game_001 (default flags) rather than PrizedZeroPlayCustomSlot!
    settings.GetOrCreateGameMeta("/roms/NewGame.nds");
    EXPECT_TRUE(settings.FindGameMeta("/roms/NewGame.nds") != nullptr);
    EXPECT_TRUE(settings.FindGameMeta("/roms/PrizedZeroPlayCustomSlot.nds") != nullptr);
}

TEST_CASE(SettingsAndMetadata, CorruptedSettingsNotWipedByServiceLoad)
{
    f_mkdir("/_pico");
    const char* broken = "{ \"theme\": \"sakura\", broken_json ";
    File f;
    EXPECT_EQ(f.Open("/_pico/settings.json", FA_WRITE | FA_CREATE_ALWAYS), FR_OK);
    u32 w = 0;
    f.Write(broken, strlen(broken), w);
    f.Close();

    JsonAppSettingsService svc("/_pico/settings.json");
    // Service must preserve the user's broken file rather than silently overwriting it!
    std::string after = readHostFileString("/_pico/settings.json");
    EXPECT_STREQ(after.c_str(), broken);
}

TEST_CASE(SettingsAndMetadata, GameCode4CharExtractionWithoutPrecisionFmt)
{
    char codeBuf[5] = { };
    EXPECT_EQ(StringUtil::CopyGameCode4(codeBuf, "AENE01", sizeof(codeBuf)), 4u);
    EXPECT_STREQ(codeBuf, "AENE");

    EXPECT_EQ(StringUtil::CopyGameCode4(codeBuf, "HB", sizeof(codeBuf)), 2u);
    EXPECT_STREQ(codeBuf, "HB");

    EXPECT_EQ(StringUtil::CopyGameCode4(codeBuf, nullptr, sizeof(codeBuf)), 0u);
    EXPECT_STREQ(codeBuf, "");
}

TEST_CASE(SettingsAndMetadata, ActivityAnchorDateFallsBackWhenRtcWindowEmpty)
{
    AppSettings settings;
    // Populate 14 consecutive days ending 2026-12-15
    for (u8 d = 2; d <= 15; ++d)
        settings.RecordDailyLaunch(AppSettings::PackDate(2026, 12, d));

    // When RTC clock is stuck at 2000-01-01 (no hits in RTC 14-day window), anchor must fall back to 2026-12-15
    u16 fallbackAnchor = settings.ResolveActivityAnchorDate(2000, 1, 1);
    EXPECT_EQ(fallbackAnchor, AppSettings::PackDate(2026, 12, 15));

    // When RTC matches within 14 days (e.g. 2026-12-18), keep RTC date as anchor
    u16 inWindowAnchor = settings.ResolveActivityAnchorDate(2026, 12, 18);
    EXPECT_EQ(inWindowAnchor, AppSettings::PackDate(2026, 12, 18));
}
