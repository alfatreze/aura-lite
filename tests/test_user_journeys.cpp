#include "test_framework.h"
#include "host_fs.h"
#include "animation/KineticScroller.h"
#include "core/StringUtil.h"
#include "gui/input/InputRepeater.h"
#include "gui/input/SampledInputProvider.h"
#include "romBrowser/SdFolder.h"
#include "romBrowser/SdFolderFactory.h"
#include "romBrowser/RomBrowserStateMachine.h"
#include "romBrowser/FileType/IFileTypeProvider.h"
#include "romBrowser/FileType/UnknownFileType.h"
#include "services/settings/AppSettings.h"
#include "services/settings/JsonAppSettingsSerializer.h"
#include "themes/sakura/SakuraColorPalette.h"
#include "fat/File.h"
#include <cstring>
#include <vector>

namespace
{
    class JourneyKeySrc : public IKeyInputSource
    {
    public:
        InputKey keys = InputKey::None;
        InputKey Sample() const override { return keys; }
    };

    class JourneyTouchSrc : public ITouchInputSource
    {
    public:
        bool down = false;
        Point pt{ 0, 0 };
        bool Sample(Point& dst) const override
        {
            dst = pt;
            return down;
        }
    };

    class JourneyNdsFileType : public FileType
    {
    public:
        JourneyNdsFileType() : FileType("nds", FileTypeClassification::Game) { }
    };

    class JourneyFileTypeProvider : public IFileTypeProvider
    {
        JourneyNdsFileType _nds;
    public:
        const FileType* GetFileType(const TCHAR* path) const override
        {
            if (path && strlen(path) >= 4 && strcasecmp(path + strlen(path) - 4, ".nds") == 0)
                return &_nds;
            return &UnknownFileType::sInstance;
        }
    };

    void writeDummyFile(const char* dsPath, const char* content)
    {
        File f;
        f.Open(dsPath, FA_WRITE | FA_CREATE_ALWAYS);
        u32 w = 0;
        f.Write(content, static_cast<u32>(strlen(content)), w);
        f.Close();
    }
}

// USER 1: Maya - Casual Nostalgic DS/3DS Gamer (Stylus, Clean Names, Gift Wrap, Favorites, Activity)
TEST_CASE(UserJourneys, User1MayaCasualGamerFlow)
{
    f_mkdir("/_pico");
    f_mkdir("/maya_roms");
    writeDummyFile("/maya_roms/0042 - Electroplankton (USA) (En,Fr,De,Es,It).nds", "ROM1");
    writeDummyFile("/maya_roms/0118 - Nintendogs - Dachshund & Friends (USA).nds", "ROM2");
    writeDummyFile("/maya_roms/Animal Crossing - Wild World (USA).nds", "ROM3");

    // 1. Maya enables clean filenames and 3DS Gift Wrap Mode
    AppSettings settings;
    settings.cleanFilenames = true;
    settings.giftWrapMode = true;
    settings.showCalendar = true;
    settings.theme = "sakura";
    settings.favorites.push_back("/maya_roms/0042 - Electroplankton (USA) (En,Fr,De,Es,It).nds");

    // Verify clean display title
    char clean[128];
    StringUtil::CleanRomDisplayName(clean, "0042 - Electroplankton (USA) (En,Fr,De,Es,It).nds", sizeof(clean));
    EXPECT_STREQ(clean, "Electroplankton");

    // 2. Maya unwraps Electroplankton & plays twice today
    auto& meta = settings.GetOrCreateGameMeta("/maya_roms/0042 - Electroplankton (USA) (En,Fr,De,Es,It).nds");
    meta.unwrapped = true;
    meta.playCount = 2;
    meta.firstPlayedDate = AppSettings::PackDate(2026, 12, 14);
    meta.lastPlayedDate = AppSettings::PackDate(2026, 12, 15);
    settings.RecordDailyLaunch(meta.lastPlayedDate);
    settings.RecordDailyLaunch(meta.lastPlayedDate);

    // 3. Stylus kinetic flick scroll + rubber-band settle
    KineticScroller scroller;
    scroller.SetBounds(0, 320);
    scroller.BeginDrag(0);
    scroller.UpdateDrag(22);
    scroller.UpdateDrag(44);
    scroller.UpdateDrag(64);
    scroller.EndDrag();
    EXPECT_TRUE(scroller.IsCoasting());
    for (int f = 0; f < 120; f++)
        scroller.Update();
    EXPECT_FALSE(scroller.IsMoving());
    EXPECT_TRUE(scroller.GetValue() >= 0 && scroller.GetValue() <= 320);

    // 4. Settings survive save/load cycle intact
    JsonAppSettingsSerializer ser;
    ser.Serialize(&settings, "/_pico/maya_settings.json");
    AppSettings reloaded;
    EXPECT_TRUE(ser.Deserialize(&reloaded, "/_pico/maya_settings.json"));
    EXPECT_TRUE(reloaded.giftWrapMode);
    EXPECT_EQ(reloaded.favorites.size(), 1u);
    EXPECT_EQ(reloaded.dailyLog.size(), 1u);
    EXPECT_EQ(reloaded.dailyLog[0].launches, 2);
}

// USER 2: Dev - Power Collector / Tinkerer (Large Library, Numeric Search, Desc Sort, Save Slots, Hide)
TEST_CASE(UserJourneys, User2DevPowerCollectorFlow)
{
    f_mkdir("/_pico");
    f_mkdir("/dev_library");
    for (int i = 1; i <= 40; i++)
    {
        char p[96];
        snprintf(p, sizeof(p), "/dev_library/%04d - Collection Game %02d (USA).nds", i, i);
        writeDummyFile(p, "ROM");
    }
    writeDummyFile("/dev_library/Pokemon Black 2 (USA).nds", "PK2");
    writeDummyFile("/dev_library/Mr. Bean (Europe).nds", "BEAN");
    writeDummyFile("/dev_library/Unwanted Demo.nds", "HIDE");

    AppSettings settings;
    settings.hiddenPaths.push_back("/dev_library/Unwanted Demo.nds");

    // Customize save slot on Collection Game 01 (never evicted even with 0 plays)
    auto& g1 = settings.GetOrCreateGameMeta("/dev_library/0001 - Collection Game 01 (USA).nds");
    g1.saveSlot = 2; // Slot 3
    g1.cheatsEnabled = false;

    // Numeric search title check
    JourneyFileTypeProvider ftp;
    SdFolderFactory factory(&ftp);
    auto folder = factory.CreateFromPath("/dev_library");
    EXPECT_TRUE(folder != nullptr);

    SdFolderFilterSortParams params(SdFolderSortType::Name, SdFolderSortDirection::Descending, false);
    params.currentFolderPath = "/dev_library";
    params.hiddenPaths = &settings.hiddenPaths;
    params.searchQuery = "Black 2";
    u32 matchCount = 0;
    auto matches = folder->FilterAndSort(params, matchCount);
    EXPECT_EQ(matchCount, 1u);
    if (matchCount == 1u)
        EXPECT_STREQ(matches[0]->GetFileName(), "Pokemon Black 2 (USA).nds");

    // Clear search and verify descending sort excludes hidden file cleanly
    params.searchQuery = nullptr;
    u32 allCount = 0;
    auto allDesc = folder->FilterAndSort(params, allCount);
    EXPECT_EQ(allCount, 42u); // 40 + Pokemon Black 2 + Mr. Bean; Unwanted Demo hidden!
    if (allCount > 0)
        EXPECT_STREQ(allDesc[0]->GetFileName(), "Pokemon Black 2 (USA).nds");

    // Clean title check on Mr. Bean
    char cleanBean[64];
    StringUtil::CleanRomDisplayName(cleanBean, "Mr. Bean (Europe).nds", sizeof(cleanBean));
    EXPECT_STREQ(cleanBean, "Mr. Bean");
}

// USER 3: Sam - One-Handed / D-Pad-Only & Media/Accessibility User
TEST_CASE(UserJourneys, User3SamDpadOnlyAndMediaFlow)
{
    // 1. Verify sustained D-pad hold + direction change never emits phantom Releases
    JourneyKeySrc keySrc;
    JourneyTouchSrc touchSrc;
    SampledInputProvider sampled(&keySrc, &touchSrc);
    InputRepeater repeater(&sampled, InputKey::DpadUp | InputKey::DpadDown | InputKey::DpadLeft | InputKey::DpadRight, 12, 4);

    // Hold DpadUp for 20 frames (scrolling list with thumb only)
    keySrc.keys = InputKey::DpadUp;
    int triggeredCount = 0;
    int falseReleaseCount = 0;
    for (int f = 0; f < 20; f++)
    {
        sampled.Sample();
        repeater.Update();
        if (repeater.Triggered(InputKey::DpadUp))
            triggeredCount++;
        if (repeater.Released(InputKey::DpadUp))
            falseReleaseCount++;
    }
    EXPECT_TRUE(triggeredCount >= 2);
    EXPECT_EQ(falseReleaseCount, 0);

    // 2. Verify State Machine enters GameInfo and closes cleanly back to Browser
    RomBrowserStateMachine sm;
    sm.Fire(RomBrowserStateTrigger::Navigate);
    sm.Update();
    sm.Fire(RomBrowserStateTrigger::FolderLoadDone);
    sm.Update();
    sm.Fire(RomBrowserStateTrigger::ShowGameInfo);
    sm.Update();
    EXPECT_EQ(static_cast<int>(sm.GetCurrentState()), static_cast<int>(RomBrowserState::GameInfo));
    sm.Fire(RomBrowserStateTrigger::HideGameInfo);
    sm.Update();
    EXPECT_EQ(static_cast<int>(sm.GetCurrentState()), static_cast<int>(RomBrowserState::Browser));

    // 3. Light theme contrast & twilight non-misclassification
    AppSettings settings;
    settings.theme = "twilight";
    settings.darkModeOverride = 0;
    Rgb<8, 8, 8> primary(0, 0, 0);
    bool darkMode = false;
    SakuraColorPalette::ResolveForStandalone(settings, primary, darkMode);
    EXPECT_TRUE(darkMode);
}
