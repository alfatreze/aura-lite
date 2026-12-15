#include "test_framework.h"
#include "host_fs.h"
#include "romBrowser/RomBrowserStateMachine.h"
#include "themes/ThemeRepository.h"
#include "themes/ThemeInfoFactory.h"
#include "themes/sakura/SakuraColorPalette.h"
#include "fat/File.h"
#include <sys/wait.h>
#include <unistd.h>

TEST_CASE(StateMachineAndThemes, ValidTransitionsAndTriggerLifecycle)
{
    RomBrowserStateMachine sm;
    EXPECT_EQ(static_cast<int>(sm.GetCurrentState()), static_cast<int>(RomBrowserState::Start));

    sm.Fire(RomBrowserStateTrigger::Navigate);
    sm.Update();
    EXPECT_EQ(static_cast<int>(sm.GetCurrentState()), static_cast<int>(RomBrowserState::LoadingFolder));

    sm.Fire(RomBrowserStateTrigger::FolderLoadDone);
    sm.Update();
    EXPECT_EQ(static_cast<int>(sm.GetCurrentState()), static_cast<int>(RomBrowserState::Browser));

    sm.Fire(RomBrowserStateTrigger::ShowGameInfo);
    sm.Update();
    EXPECT_EQ(static_cast<int>(sm.GetCurrentState()), static_cast<int>(RomBrowserState::GameInfo));

    sm.Fire(RomBrowserStateTrigger::HideGameInfo);
    sm.Update();
    EXPECT_EQ(static_cast<int>(sm.GetCurrentState()), static_cast<int>(RomBrowserState::Browser));

    sm.Fire(RomBrowserStateTrigger::ShowDisplaySettings);
    sm.Update();
    EXPECT_EQ(static_cast<int>(sm.GetCurrentState()), static_cast<int>(RomBrowserState::DisplaySettings));

    sm.Fire(RomBrowserStateTrigger::HideDisplaySettings);
    sm.Update();
    EXPECT_EQ(static_cast<int>(sm.GetCurrentState()), static_cast<int>(RomBrowserState::Browser));

    sm.Fire(RomBrowserStateTrigger::ShowToolsHub);
    sm.Update();
    EXPECT_EQ(static_cast<int>(sm.GetCurrentState()), static_cast<int>(RomBrowserState::ToolsHub));

    sm.Fire(RomBrowserStateTrigger::HideToolsHub);
    sm.Update();
    EXPECT_EQ(static_cast<int>(sm.GetCurrentState()), static_cast<int>(RomBrowserState::Browser));
}

TEST_CASE(StateMachineAndThemes, MissingThemesFolderDoesNotCrash)
{
    pid_t pid = fork();
    if (pid == 0)
    {
        ThemeRepository repo;
        repo.Initialize();
        bool ok = (repo.GetThemeCount() == 0) && (repo.LoadThemeInfo(0) == nullptr);
        _exit(ok ? 0 : 2);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    EXPECT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0);
}

TEST_CASE(StateMachineAndThemes, ThemeRepositoryParsesSakuraThemes)
{
    f_mkdir("/_pico");
    f_mkdir("/_pico/themes");
    f_mkdir("/_pico/themes/sakura");
    f_mkdir("/_pico/themes/sakura-light");

    auto writeJson = [](const char* path, const char* body)
    {
        File f;
        f.Open(path, FA_WRITE | FA_CREATE_ALWAYS);
        u32 w = 0;
        f.Write(body, strlen(body), w);
        f.Close();
    };
    writeJson("/_pico/themes/sakura/theme.json",
        R"({"type":"Sakura","name":"Sakura Night","description":"Default","author":"Abel","primaryColor":{"r":255,"g":141,"b":184},"darkTheme":true})");
    writeJson("/_pico/themes/sakura-light/theme.json",
        R"({"type":"Sakura","name":"Sakura Daylight","description":"Light","author":"Abel","primaryColor":{"r":235,"g":90,"b":145},"darkTheme":false})");

    ThemeRepository repo;
    repo.Initialize();
    EXPECT_EQ(repo.GetThemeCount(), 2u);
    auto t0 = repo.LoadThemeInfo(0);
    auto t1 = repo.LoadThemeInfo(1);
    EXPECT_TRUE(t0 != nullptr && t1 != nullptr);
    if (t0)
    {
        EXPECT_STREQ(t0->GetFolderName(), "sakura");
        EXPECT_TRUE(t0->GetIsDarkTheme());
    }
    if (t1)
    {
        EXPECT_STREQ(t1->GetFolderName(), "sakura-light");
        EXPECT_FALSE(t1->GetIsDarkTheme());
    }
}

TEST_CASE(StateMachineAndThemes, SakuraColorPaletteStandaloneDarkLightDetection)
{
    AppSettings settings;
    Rgb<8, 8, 8> primary(0, 0, 0);
    bool darkMode = false;

    // Auto with "sakura" -> Dark
    settings.theme = "sakura";
    settings.darkModeOverride = 0;
    SakuraColorPalette::ResolveForStandalone(settings, primary, darkMode);
    EXPECT_TRUE(darkMode);

    // Auto with "Sakura_Light" (mixed case!) -> Light
    settings.theme = "Sakura_Light";
    SakuraColorPalette::ResolveForStandalone(settings, primary, darkMode);
    EXPECT_FALSE(darkMode);

    // Auto with "twilight" (contains "light" substring, NOT a light theme!) -> Dark
    settings.theme = "twilight";
    SakuraColorPalette::ResolveForStandalone(settings, primary, darkMode);
    EXPECT_TRUE(darkMode);

    // Auto with "moonlight" -> Dark
    settings.theme = "moonlight";
    SakuraColorPalette::ResolveForStandalone(settings, primary, darkMode);
    EXPECT_TRUE(darkMode);

    // Force overrides
    settings.darkModeOverride = 1; // Force Dark
    settings.theme = "sakura-light";
    SakuraColorPalette::ResolveForStandalone(settings, primary, darkMode);
    EXPECT_TRUE(darkMode);

    settings.darkModeOverride = 2; // Force Light
    settings.theme = "sakura";
    SakuraColorPalette::ResolveForStandalone(settings, primary, darkMode);
    EXPECT_FALSE(darkMode);

    // All 10 curated theme folders
    EXPECT_FALSE(SakuraColorPalette::IsLightThemeFolderName("sakura"));
    EXPECT_TRUE(SakuraColorPalette::IsLightThemeFolderName("sakura-light"));
    EXPECT_FALSE(SakuraColorPalette::IsLightThemeFolderName("midnight-ocean"));
    EXPECT_TRUE(SakuraColorPalette::IsLightThemeFolderName("matcha-cream"));
    EXPECT_FALSE(SakuraColorPalette::IsLightThemeFolderName("cyber-berry"));
    EXPECT_TRUE(SakuraColorPalette::IsLightThemeFolderName("sunset-peach"));
    EXPECT_TRUE(SakuraColorPalette::IsLightThemeFolderName("lavender-mist"));
    EXPECT_FALSE(SakuraColorPalette::IsLightThemeFolderName("forest-moss"));
    EXPECT_TRUE(SakuraColorPalette::IsLightThemeFolderName("porcelain-mono"));
    EXPECT_FALSE(SakuraColorPalette::IsLightThemeFolderName("oled-pitch"));

    // ContrastAccentInk: unchanged in dark mode, darkened in light mode for legibility
    Rgb<8, 8, 8> brightPink(255, 141, 184);
    auto darkInk = SakuraColorPalette::ContrastAccentInk(brightPink, true);
    auto lightInk = SakuraColorPalette::ContrastAccentInk(brightPink, false);
    EXPECT_EQ(darkInk.r, 255);
    EXPECT_EQ(darkInk.g, 141);
    EXPECT_EQ(darkInk.b, 184);
    EXPECT_TRUE(lightInk.r < brightPink.r);
    EXPECT_TRUE(lightInk.g < brightPink.g);
    EXPECT_TRUE(lightInk.b < brightPink.b);
}
