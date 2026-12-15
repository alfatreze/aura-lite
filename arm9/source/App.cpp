#include "common.h"
#include <algorithm>
#include <ctime>
#include <vector>
#include <libtwl/mem/memVram.h>
#include <libtwl/gfx/gfx.h>
#include <libtwl/gfx/gfxOam.h>
#include <libtwl/gfx/gfxPalette.h>
#include <libtwl/gfx/gfxBackground.h>
#include <libtwl/gfx/gfxStatus.h>
#include <libtwl/gfx/gfx3d.h>
#include <libtwl/gfx/gfx3dCmd.h>
#include <libtwl/sys/sysPower.h>
#include "animation/Animator.h"
#include "gui/materialDesign.h"
#include "themes/material/MaterialColorSchemeFactory.h"
#include "core/math/ColorConverter.h"
#include "core/math/RgbMixer.h"
#include "core/mini-printf.h"
#include "core/String.h"
#include "fat/Directory.h"
#include "gui/GraphicsContext.h"
#include "romBrowser/views/ChipView.h"
#include "picoLoaderBootstrap.h"
#include "romBrowser/DisplayMode/RomBrowserDisplayModeFactory.h"
#include "romBrowser/Theme/Material/MaterialThemeFileIconFactory.h"
#include "romBrowser/views/NdsGameDetailsBottomSheetView.h"
#include "romBrowser/views/GameContextDrawerView.h"
#include "romBrowser/views/cheats/CheatsBottomSheetView.h"
#include "romBrowser/views/DisplaySettingsBottomSheetView.h"
#include "romBrowser/views/ToolsHubDialogView.h"
#include "romBrowser/views/SearchKeyboardDialogView.h"
#include "bgm/AudioStreamPlayer.h"
#include "bgm/BgmService.h"
#include "bgm/UiSoundService.h"
#include "themes/ThemeInfoFactory.h"
#include "themes/ThemeFactory.h"
#include "themes/sakura/SakuraColorPalette.h"
#include "gui/Gx.h"
#include "splashTop.h"
#include "aura/aura_launch_state.h"
#include "services/loader/LoaderCaps.h"
#include "services/settings/BackdropFxCatalog.h"
#include "App.h"

#define SPLASH_FRAMES       44

static bool sSplashShown = false;
static bool sBootShuffleSavePending = false;
static int sBootArgc = 0;
static const char* const* sBootArgv = nullptr;
static bool sBootLaunchConsumed = false;

void App::SetBootArguments(int argc, const char* const* argv)
{
    sBootArgc = argc;
    sBootArgv = argv;
}

App::App(IAppSettingsService& appSettingsService, IBgmService& bgmService)
    : _mainObjPltt(GFX_PLTT_OBJ_MAIN)
    , _mainObjVram(GFX_OBJ_MAIN)
    , _mainObjDialogVram(GFX_OBJ_MAIN, 128 * 1024)
    , _subObjVram(GFX_OBJ_SUB)
    , _textureVram((vu16*)0x06860000)
    , _texturePaletteVram((vu16*)0x6880000)
    , _mainVramContext(nullptr, &_mainObjVram, &_textureVram, &_texturePaletteVram)
    , _subVramContext(nullptr, &_subObjVram, nullptr, nullptr)
    , _appSettingsService(appSettingsService)
    , _bgmService(bgmService)
    , _inputProvider(&_keyInputSource, &_touchInputSource)
    , _inputRepeater(&_inputProvider,
        InputKey::DpadLeft | InputKey::DpadRight | InputKey::DpadUp | InputKey::DpadDown,
        25, 8)
    , _romBrowserController(&appSettingsService, &_ioTaskQueue, &_bgTaskQueue)
    , _displaySettingsBottomSheetViewModel(&_romBrowserController)
    , _romBrowserBottomScreenViewModel(&_romBrowserController)
    , _dialogPresenter(&_focusManager, &_mainObjDialogVram) { }

void App::InitVramMapping() const
{
    mem_setVramAMapping(MEM_VRAM_AB_TEX_SLOT_1);
    mem_setVramBMapping(MEM_VRAM_AB_MAIN_OBJ_00000);
    mem_setVramCMapping(MEM_VRAM_C_SUB_BG_00000);
    mem_setVramDMapping(MEM_VRAM_D_TEX_SLOT_0);
    mem_setVramEMapping(MEM_VRAM_E_TEX_PLTT_SLOT_0123);
    mem_setVramFMapping(MEM_VRAM_FG_MAIN_BG_00000);
    mem_setVramGMapping(MEM_VRAM_FG_MAIN_BG_04000);
    mem_setVramHMapping(MEM_VRAM_H_SUB_BG_EXT_PLTT_SLOT_0123);
    mem_setVramIMapping(MEM_VRAM_I_SUB_OBJ_00000);
}

void App::DisplaySplashScreen() const
{
    if (!sSplashShown)
    {
        dma_ntrCopy32(3, splashTopTiles, GFX_BG_SUB, splashTopTilesLen);
        dma_ntrCopy32(3, splashTopMap, (u8*)GFX_BG_SUB + 0x3000, splashTopMapLen);
        mem_setVramHMapping(MEM_VRAM_H_LCDC);
        dma_ntrCopy32(3, splashTopPal, (void*)0x0689A000, splashTopPalLen);
        mem_setVramHMapping(MEM_VRAM_H_SUB_BG_EXT_PLTT_SLOT_0123);

        VBlank::Wait();

        sys_setMainEngineToBottomScreen();
        REG_DISPCNT_SUB = 0x40211015;
        REG_BG1HOFS_SUB = 0;
        REG_BG1VOFS_SUB = 0;
        REG_BG1CNT_SUB = 0x0680;
        REG_DISPCNT_SUB |= 1 << 9;
        REG_BLDCNT_SUB = 0x3D42;
        REG_BLDALPHA_SUB = 0x10;
        REG_MASTER_BRIGHT_SUB = 0;
    }
    else
    {
        VBlank::Wait();
        sys_setMainEngineToBottomScreen();
        REG_DISPCNT_SUB = 0x40211015;
        REG_BLDCNT_SUB = 0;
        REG_MASTER_BRIGHT = 0x4010;
        REG_MASTER_BRIGHT_SUB = 0x4010;
    }
}

static std::unique_ptr<ThemeInfo> resolveThemeInfoOrCanonical(const char* themeId)
{
    ThemeInfoFactory themeInfoFactory;
    if (themeId && themeId[0] != 0)
    {
        if (auto fromFolder = themeInfoFactory.CreateFromThemeFolder(themeId))
            return fromFolder;
        if (auto canonical = aura::FindCanonicalTheme(themeId))
        {
            return std::make_unique<ThemeInfo>(
                canonical->id.c_str(),
                ThemeType::Sakura,
                canonical->name.c_str(),
                canonical->description.c_str(),
                canonical->author.c_str(),
                Rgb<8, 8, 8>(canonical->primaryColor.r, canonical->primaryColor.g, canonical->primaryColor.b),
                canonical->darkTheme);
        }
    }
    return nullptr;
}

void App::ApplySakuraThemeCustomization(bool liveUpdate)
{
    const auto& s = _appSettingsService.GetAppSettings();
    gUiSoundService.SetEnabled(s.uiSoundsEnabled);

    Rgb<8, 8, 8> primary = _theme->GetDefaultPrimaryColor();
    bool darkMode = _theme->GetDefaultDarkMode();
    if (auto ti = resolveThemeInfoOrCanonical(s.theme.GetString()))
    {
        primary = ti->GetPrimaryColor();
        darkMode = ti->GetIsDarkTheme();
    }
    if (s.accentPreset > 0 && s.accentPreset < SakuraColorPalette::PRESET_COUNT)
        primary = SakuraColorPalette::PRESET_COLORS[s.accentPreset];
    if (s.darkModeOverride == 1)
        darkMode = true;
    else if (s.darkModeOverride == 2)
        darkMode = false;
    _theme->UpdateColorScheme(primary, darkMode);

    _dialogPresenter.SetReducedMotion(s.reducedMotion);
    if (_bottomBackground)
    {
        _bottomBackground->SetPetalDensity(s.petalDensity);
        _bottomBackground->SetBackdropFxMode(
            static_cast<u8>(ResolveDsBackdropFxFromCatalog(s.backdropFxId.GetString(), s.reducedMotion)));
    }

    if (liveUpdate)
    {
        if (_topBackground)
            _topBackground->LoadResources(*_theme, _subVramContext);
        UpdateMainBgPalettes();
        _changeDisplayMode = true;
    }
}

void App::UpdateMainBgPalettes() const
{
    const auto& materialColorScheme = _theme->GetMaterialColorScheme();
    auto scrimBlendColor = Rgb<8, 8, 8>(
        materialColorScheme.inverseOnSurface.r + (materialColorScheme.scrim.r - materialColorScheme.inverseOnSurface.r) * 5 / 16,
        materialColorScheme.inverseOnSurface.g + (materialColorScheme.scrim.g - materialColorScheme.inverseOnSurface.g) * 5 / 16,
        materialColorScheme.inverseOnSurface.b + (materialColorScheme.scrim.b - materialColorScheme.inverseOnSurface.b) * 5 / 16);

    RgbMixer::MakeGradientPalette((u16*)GFX_PLTT_BG_MAIN, scrimBlendColor, materialColorScheme.GetColor(md::sys::color::surfaceContainerLow));

    GFX_PLTT_BG_MAIN[0] = ColorConverter::ToGBGR565(materialColorScheme.inverseOnSurface);
    GFX_PLTT_BG_MAIN[31] = ColorConverter::ToGBGR565(materialColorScheme.scrim);
}

void App::LoadTheme()
{
    if (!sSplashShown)
    {
        AppSettingsGuard lock(&_appSettingsService);
        auto& settings = _appSettingsService.GetAppSettings();
        if (settings.themeShuffleMode == 1)
        {
            u32 range = static_cast<u32>(SakuraColorPalette::PRESET_COUNT - 1);
            u8 next = static_cast<u8>(1 + gRandomGenerator->NextU32(range));
            if (next == settings.accentPreset && range > 1)
                next = static_cast<u8>(1 + (next % range));
            if (next != settings.accentPreset)
            {
                settings.accentPreset = next;
                sBootShuffleSavePending = true;
            }
        }
        else if (settings.themeShuffleMode == 2)
        {
            std::vector<String<char, 64>> themes;
            Directory dir;
            if (dir.Open("/_pico/themes") == FR_OK)
            {
                FILINFO fi;
                while (themes.size() < 64 && dir.Read(&fi) == FR_OK && fi.fname[0] != 0)
                {
                    if ((fi.fattrib & AM_DIR) == 0 || fi.fname[0] == '.')
                        continue;
                    char probe[128];
                    mini_snprintf(probe, sizeof(probe), "/_pico/themes/%s/theme.json", fi.fname);
                    FILINFO dummy;
                    if (f_stat(probe, &dummy) == FR_OK)
                        themes.emplace_back(fi.fname);
                }
            }
            if (themes.size() >= 2)
            {
                u32 pick = gRandomGenerator->NextU32(static_cast<u32>(themes.size()));
                if (strcasecmp(themes[pick].GetString(), settings.theme.GetString()) == 0)
                    pick = (pick + 1) % themes.size();
                settings.theme = themes[pick];
                sBootShuffleSavePending = true;
            }
        }
    }

    String<char, 64> resolvedTheme = _appSettingsService.GetAppSettings().theme;
    if (_appSettingsService.GetAppSettings().autoDayNight)
    {
        time_t now = time(nullptr);
        struct tm* tmNow = localtime(&now);
        u8 hour = tmNow ? static_cast<u8>(tmNow->tm_hour) : 12;
        resolvedTheme = _appSettingsService.GetAppSettings().ResolveActiveThemeForHour(hour);
    }

    auto themeInfo = resolveThemeInfoOrCanonical(resolvedTheme.GetString());
    if (!themeInfo)
    {
        LOG_DEBUG("Failed to load theme '%s'. Using fallback theme.\n", _appSettingsService.GetAppSettings().theme.GetString());
        themeInfo = ThemeInfoFactory().CreateFallbackTheme();
    }
    _theme = ThemeFactory().CreateFromThemeInfo(themeInfo.get());
    themeInfo.reset();
    _theme->LoadRomBrowserResources(_mainVramContext, _subVramContext);
    _topBackground = _theme->CreateRomBrowserTopBackground();
    _bottomBackground = _theme->CreateRomBrowserBottomBackground();
    ApplySakuraThemeCustomization(false);
    _topBackground->LoadResources(*_theme, _subVramContext);
    _bottomBackground->LoadResources(*_theme, _mainVramContext);
}

void App::VCountIrq()
{
    _mainObjPltt.VCount();
}

void App::Run()
{
    if (!sBootLaunchConsumed)
    {
        sBootLaunchConsumed = true;
        uint32_t playFrames = 0;
        const bool hasPlayFrames = aura_parse_playframes_arg(sBootArgc, sBootArgv, &playFrames);
        sBootArgc = 0;
        sBootArgv = nullptr;
        if (RestoreNdsBootstrapIniTx() == NdsBootstrapRestoreStatus::FailedPreserveEvidence)
            LOG_WARNING("nds-bootstrap.ini recovery blocked; preserving evidence\n");
        ConsumeLaunchStateAndCreditPlaytime(hasPlayFrames ? playFrames : 0u);
    }

    _romBrowserController.LoadActiveProfileOnBoot();

    InitVramMapping();
    DisplaySplashScreen();
    gx_init();

    _chipViewVram = ChipView::UploadGraphics(_mainObjVram);
    _iconButtonViewVram = IconButton2DView::UploadGraphics(_mainObjVram);

    mem_setVramEMapping(MEM_VRAM_E_LCDC);
    _rgb6Palette.UploadGraphics(_mainVramContext);
    mem_setVramEMapping(MEM_VRAM_E_TEX_PLTT_SLOT_0123);

    _dialogPresenter.InitVram();

    RefreshDsBackdropFxCatalog();
    LoadTheme();

    _ioTaskQueue.StartThread(1, _ioTaskThreadStack, sizeof(_ioTaskThreadStack));
    _bgTaskQueue.StartThread(2, _bgTaskThreadStack, sizeof(_bgTaskThreadStack));

    StoreVramState(_vramStateBeforeMakeBottomScreenView);

    _displaySettingsBottomSheetViewModel.SetBgmService(&_bgmService);

    _romBrowserBottomScreenView = RomBrowserBottomScreenView::CreateShared(
        &_romBrowserBottomScreenViewModel,
        RomBrowserDisplayModeFactory().GetRomBrowserDisplayMode(
            _romBrowserController.GetRomBrowserDisplaySettings().layout),
        _theme->GetThemeFileIconFactory(),
        _theme->GetRomBrowserViewFactory(),
        &_vblankTextureLoader,
        &_theme->GetMaterialColorScheme(),
        _theme->GetFontRepository());
    _romBrowserBottomScreenView->SetBgmService(&_bgmService);
    _romBrowserBottomScreenView->SetFocusManager(&_focusManager);
    _romBrowserBottomScreenView->InitVram(_mainVramContext);

    StoreVramState(_vramStateAfterMakeBottomScreenView);

    UpdateMainBgPalettes();
    REG_DISPCNT = 0x211F1B;
    REG_BG0HOFS = 0;
    REG_BG0VOFS = 0;
    REG_BG0CNT = 3;

    Gx::MtxMode(GX_MTX_MODE_PROJECTION);
    mtx43_t orthoMtx =
    {
        2048, 0, 0,
        0, -21845, 0,
        0, 0, 4096 >> 5,
        -4096, 4096, 0
    };
    Gx::MtxLoad43(&orthoMtx);

    _vcountIrqStarted = false;
    rtos_disableIrqMask(RTOS_IRQ_VCOUNT);
    rtos_setIrqFunc(RTOS_IRQ_VCOUNT, [] (u32 mask) { ((App*)gProcessManager.GetRunningProcess())->VCountIrq(); });

    LOG_DEBUG("Amount of main obj vram used: %d\n", _mainObjVram.GetState());

    _ioTaskQueue.Enqueue([this] (const vu8& cancelRequested)
    {
        if (sBootShuffleSavePending)
        {
            sBootShuffleSavePending = false;
            _appSettingsService.Save();
        }
        _bgmService.StartBgmFromConfig();
        return TaskResult<void>::Completed();
    });

    if ((_keyInputSource.Sample() & InputKey::B) != InputKey::None)
    {
        _romBrowserController.TryQuickBootLastGame();
    }

    const bool reducedMotion = _appSettingsService.GetAppSettings().reducedMotion;
    _fadeAnimator = Animator(16, 0, reducedMotion ? 0 : (sSplashShown ? 10 : 16), &md::sys::motion::easing::linear);

    MainLoop();
    sSplashShown = true;

    _bgmService.StopBgm();
    rtos_disableIrqMask(RTOS_IRQ_VCOUNT);
    rtos_setIrqFunc(RTOS_IRQ_VCOUNT, nullptr);
}

void App::MainLoop()
{
    bool fadeIn = true;
    const bool returningFast = sSplashShown;
    sSplashShown = true;
    int fadeWaitFrames = returningFast ? 0 : SPLASH_FRAMES;
    while (true)
    {
        Update();
        Draw();
        VBlank::Wait();
        VBlank();
        if (_exit)
        {
            bool fadeComplete = _fadeAnimator.Update();
            REG_MASTER_BRIGHT = 0x4000 | _fadeAnimator.GetValue();
            REG_MASTER_BRIGHT_SUB = 0x4000 | _fadeAnimator.GetValue();
            if (fadeComplete)
            {
                break;
            }
        }
        else if (fadeIn)
        {
            if (fadeWaitFrames)
            {
                fadeWaitFrames--;
                REG_BLDALPHA_SUB = 16;
                REG_MASTER_BRIGHT = 0x4010;
            }
            else
            {
                bool fadeComplete = _fadeAnimator.Update();
                if (fadeComplete)
                {
                    fadeIn = false;
                    REG_BLDCNT_SUB = 0;
                    REG_DISPCNT_SUB &= ~(1 << 9);
                    REG_MASTER_BRIGHT = 0;
                    REG_MASTER_BRIGHT_SUB = 0;
                }
                else
                {
                    int fade = _fadeAnimator.GetValue();
                    if (!returningFast)
                    {
                        REG_BLDALPHA_SUB = ((16 - fade) << 8) | fade;
                    }
                    else
                    {
                        REG_MASTER_BRIGHT_SUB = 0x4000 | fade;
                    }
                    REG_MASTER_BRIGHT = 0x4000 | fade;
                }
            }
        }
    }
}

void App::Exit()
{
    const bool reducedMotion = _appSettingsService.GetAppSettings().reducedMotion;
    _fadeAnimator.Goto(16, reducedMotion ? 0 : 16, &md::sys::motion::easing::linear);
    _exit = true;
}

void App::HandleTrigger(RomBrowserStateTrigger trigger, RomBrowserState newState)
{
    switch (trigger)
    {
        case RomBrowserStateTrigger::None:
        case RomBrowserStateTrigger::GotoSettingsScreen:
        {
            break;
        }
        case RomBrowserStateTrigger::Launch:
        {
            if (_dialogPresenter.IsBottomSheetVisible())
                _dialogPresenter.CloseDialog();
            break;
        }
        case RomBrowserStateTrigger::ShowGameInfo:
        {
            HandleShowGameInfoTrigger();
            break;
        }
        case RomBrowserStateTrigger::HideGameInfo:
        {
            HandleHideGameInfoTrigger();
            break;
        }
        case RomBrowserStateTrigger::ShowCheats:
        {
            HandleShowCheatsTrigger();
            break;
        }
        case RomBrowserStateTrigger::HideCheats:
        {
            HandleHideCheatsTrigger();
            break;
        }
        case RomBrowserStateTrigger::ShowSearch:
        {
            HandleShowSearchTrigger();
            break;
        }
        case RomBrowserStateTrigger::HideSearch:
        {
            HandleHideSearchTrigger();
            break;
        }
        case RomBrowserStateTrigger::ShowDisplaySettings:
        {
            HandleShowDisplaySettingsTrigger();
            break;
        }
        case RomBrowserStateTrigger::HideDisplaySettings:
        {
            HandleHideDisplaySettingsTrigger();
            break;
        }
        case RomBrowserStateTrigger::ShowToolsHub:
        {
            HandleShowToolsHubTrigger();
            break;
        }
        case RomBrowserStateTrigger::HideToolsHub:
        {
            HandleHideToolsHubTrigger();
            break;
        }
        case RomBrowserStateTrigger::Navigate:
        {
            if (_dialogPresenter.IsBottomSheetVisible())
                _dialogPresenter.CloseDialog();
            HandleNavigateTrigger();
            break;
        }
        case RomBrowserStateTrigger::FolderLoadDone:
        {
            HandleFolderLoadDoneTrigger();
            break;
        }
        case RomBrowserStateTrigger::ChangeDisplayMode:
        {
            _changeDisplayMode = true;
            break;
        }
    }
}

void App::HandleShowGameInfoTrigger()
{
    auto contextDrawer = GameContextDrawerView::CreateShared(
        _romBrowserController.GetTriggerFileInfo(),
        &_romBrowserController,
        _theme->GetThemeFileIconFactory(),
        &_theme->GetMaterialColorScheme(),
        _theme->GetFontRepository());
    _dialogPresenter.ShowDialog(std::move(contextDrawer));
}

void App::HandleHideGameInfoTrigger()
{
    _dialogPresenter.CloseDialog();
    if (!_dialogPresenter.GetOldFocus())
        _romBrowserBottomScreenView->Focus(_focusManager);
}

void App::HandleShowCheatsTrigger()
{
    auto cheatsViewModel = SharedPtr<CheatsViewModel>::MakeShared(_romBrowserController.GetTriggerFileInfo(), &_romBrowserController);
    auto cheatsDialog = CheatsBottomSheetView::CreateShared(
        std::move(cheatsViewModel), &_theme->GetMaterialColorScheme(), _theme->GetFontRepository(), &_focusManager);
    _dialogPresenter.ShowDialog(std::move(cheatsDialog));
}

void App::HandleHideCheatsTrigger()
{
    _dialogPresenter.CloseDialog();
    if (!_dialogPresenter.GetOldFocus())
        _romBrowserBottomScreenView->Focus(_focusManager);
}

void App::HandleShowSearchTrigger()
{
    auto searchDialog = SearchKeyboardDialogView::CreateShared(
        &_romBrowserController,
        &_theme->GetMaterialColorScheme(),
        _theme->GetFontRepository());
    _dialogPresenter.ShowDialog(std::move(searchDialog));
}

void App::HandleHideSearchTrigger()
{
    _dialogPresenter.CloseDialog();
    if (!_dialogPresenter.GetOldFocus())
        _romBrowserBottomScreenView->Focus(_focusManager);
}

void App::HandleShowDisplaySettingsTrigger()
{
    auto displaySettingsDialog = DisplaySettingsBottomSheetView::CreateShared(
        &_displaySettingsBottomSheetViewModel, &_theme->GetMaterialColorScheme(), _theme->GetFontRepository());
    displaySettingsDialog->SetGraphics(_iconButtonViewVram);
    _dialogPresenter.ShowDialog(std::move(displaySettingsDialog));
}

void App::HandleHideDisplaySettingsTrigger()
{
    _dialogPresenter.CloseDialog();
    if (!_dialogPresenter.GetOldFocus())
        _romBrowserBottomScreenView->Focus(_focusManager);
}

void App::HandleShowToolsHubTrigger()
{
    auto toolsDialog = ToolsHubDialogView::CreateShared(
        &_romBrowserController, &_theme->GetMaterialColorScheme(), _theme->GetFontRepository());
    toolsDialog->SetRandomGameCallback([] (void* arg)
    {
        auto* self = static_cast<App*>(arg);
        self->_romBrowserBottomScreenViewModel.GetRomBrowserAppBarViewModel()->TriggerRandomGame();
    }, this);
    _dialogPresenter.ShowDialog(std::move(toolsDialog));
}

void App::HandleHideToolsHubTrigger()
{
    _dialogPresenter.CloseDialog();
    if (!_dialogPresenter.GetOldFocus())
        _romBrowserBottomScreenView->Focus(_focusManager);
}

void App::HandleNavigateTrigger()
{
    if (!_romBrowserBottomScreenView->IsAppBarFocused(_focusManager))
        _focusManager.Unfocus();
}

void App::HandleFolderLoadDoneTrigger()
{
    _romBrowserTopScreenView.Reset();
    RestoreVramState(_vramStateAfterMakeBottomScreenView);
    auto displayMode = RomBrowserDisplayModeFactory().GetRomBrowserDisplayMode(
        _romBrowserController.GetRomBrowserDisplaySettings().layout);
    _romBrowserTopScreenView = RomBrowserTopScreenView::CreateShared(
        _romBrowserController.GetRomBrowserViewModel(),
        displayMode,
        _theme->GetThemeFileIconFactory(),
        _theme->GetRomBrowserViewFactory(),
        &_theme->GetMaterialColorScheme(),
        _theme->GetFontRepository());
    _romBrowserTopScreenView->InitVram(_subVramContext);
    _romBrowserBottomScreenView->RomBrowserViewModelInvalidated(_mainVramContext);
    if (!_focusManager.GetCurrentFocus())
        _romBrowserBottomScreenView->Focus(_focusManager);
}

void App::HandleChangeDisplayModeTrigger(RomBrowserState newState)
{
    _dialogPresenter.ClearOldFocus();
    RestoreVramState(_vramStateBeforeMakeBottomScreenView);
    auto displayMode = RomBrowserDisplayModeFactory().GetRomBrowserDisplayMode(
        _romBrowserController.GetRomBrowserDisplaySettings().layout);
    _romBrowserBottomScreenView = RomBrowserBottomScreenView::CreateShared(
        &_romBrowserBottomScreenViewModel,
        displayMode,
        _theme->GetThemeFileIconFactory(),
        _theme->GetRomBrowserViewFactory(),
        &_vblankTextureLoader,
        &_theme->GetMaterialColorScheme(),
        _theme->GetFontRepository());
    _romBrowserBottomScreenView->SetBgmService(&_bgmService);
    _romBrowserBottomScreenView->SetFocusManager(&_focusManager);
    _romBrowserBottomScreenView->InitVram(_mainVramContext);
    StoreVramState(_vramStateAfterMakeBottomScreenView);
    _romBrowserTopScreenView = RomBrowserTopScreenView::CreateShared(
        _romBrowserController.GetRomBrowserViewModel(),
        displayMode,
        _theme->GetThemeFileIconFactory(),
        _theme->GetRomBrowserViewFactory(),
        &_theme->GetMaterialColorScheme(),
        _theme->GetFontRepository());
    _romBrowserTopScreenView->InitVram(_subVramContext);
    _romBrowserBottomScreenView->RomBrowserViewModelInvalidated(_mainVramContext);
    if (newState == RomBrowserState::Browser)
        _romBrowserBottomScreenView->Focus(_focusManager);
}

void App::Update()
{
    const auto& stateMachine = _romBrowserController.GetStateMachine();
    _romBrowserController.Update();
    if (_romBrowserController.ConsumeThemeUpdatePending())
    {
        ApplySakuraThemeCustomization(true);
    }
    if (_romBrowserController.ConsumeUnwrapBurstPending() && _bottomBackground)
    {
        _bottomBackground->TriggerUnwrapBurst(128, 96);
    }
    auto curState = stateMachine.GetCurrentState();
    if (_changeDisplayMode)
    {
        HandleChangeDisplayModeTrigger(curState);
        _changeDisplayMode = false;
    }
    if (stateMachine.HasStateChanged())
    {
        HandleTrigger(stateMachine.GetLastTrigger(), curState);
    }

    bool isRomBrowserVisible = _romBrowserBottomScreenViewModel.IsRomBrowserVisible();
    if (isRomBrowserVisible && !_exit &&
        curState != RomBrowserState::Launching &&
        curState != RomBrowserState::GoingToSettingsScreen)
    {
        HandleInput();
    }

    if (_topBackground)
        _topBackground->Update();
    if (_bottomBackground)
        _bottomBackground->Update();

    _dialogPresenter.Update();

    _romBrowserBottomScreenView->Update();
    if (isRomBrowserVisible)
    {
        _romBrowserTopScreenView->Update();
        _romBrowserController.GetRomBrowserViewModel()->SetIconFrameCounter(
            _romBrowserController.GetRomBrowserViewModel()->GetIconFrameCounter() + 1);
    }
}

void App::Draw()
{
    gx_reset();
    Gx::Viewport(0, 0, 255, 191);
    Gx::MtxMode(GX_MTX_MODE_POSITION_VECTOR);
    Gx::MtxIdentity();

    GraphicsContext mainGraphicsContext
    {
        &_mainOam,
        &_mainObjPltt,
        &_rgb6Palette
    };
    GraphicsContext subGraphicsContext
    {
        &_subOam,
        &_subObjPltt,
        nullptr
    };

    _mainOam.Clear();
    _subOam.Clear();
    _mainObjPltt.Reset();
    _subObjPltt.Reset();
    mainGraphicsContext.SetPriority(3);
    subGraphicsContext.SetPriority(2);

    if (_topBackground)
        _topBackground->Draw(subGraphicsContext);
    if (_bottomBackground)
        _bottomBackground->Draw(mainGraphicsContext);

    if (!_changeDisplayMode && _romBrowserBottomScreenViewModel.IsRomBrowserVisible())
    {
        _romBrowserTopScreenView->Draw(subGraphicsContext);
    }

    _dialogPresenter.ApplyClipArea(mainGraphicsContext);
    if (!_changeDisplayMode)
    {
        _romBrowserBottomScreenView->Draw(mainGraphicsContext);
    }
    mainGraphicsContext.ResetClipArea();

    _dialogPresenter.Draw(mainGraphicsContext);

    _mainObjPltt.EndOfFrame();

    Gx::SwapBuffers(GX_XLU_SORT_MANUAL, GX_DEPTH_MODE_Z);
}

void App::VBlank()
{
    dma_ntrStopDirect(0); // stop hblank dma
    _inputProvider.Sample();
    _inputRepeater.Update();
    _mainOam.Apply(GFX_OAM_MAIN);
    _subOam.Apply(GFX_OAM_SUB);
    _subObjPltt.Apply(GFX_PLTT_OBJ_SUB);

    if (!_vcountIrqStarted)
    {
        rtos_ackIrqMask(RTOS_IRQ_VCOUNT);
        rtos_enableIrqMask(RTOS_IRQ_VCOUNT);
        _vcountIrqStarted = true;
    }
    _mainObjPltt.VBlank();

    if (_topBackground)
        _topBackground->VBlank();
    if (_bottomBackground)
        _bottomBackground->VBlank();

    _dialogPresenter.VBlank();

    if (_romBrowserBottomScreenViewModel.IsRomBrowserVisible())
    {
        _romBrowserTopScreenView->VBlank();
    }
    _romBrowserBottomScreenView->VBlank();

    _vblankTextureLoader.VBlank();
}

void App::StoreVramState(VramState& vramState) const
{
    vramState._mainObjVramState = _mainObjVram.GetState();
    vramState._texVramState = _textureVram.GetState();
    vramState._texPlttVramState = _texturePaletteVram.GetState();
    vramState._subObjVramState = _subObjVram.GetState();
}

void App::RestoreVramState(const VramState& vramState)
{
    _mainObjVram.SetState(vramState._mainObjVramState);
    _textureVram.SetState(vramState._texVramState);
    _texturePaletteVram.SetState(vramState._texPlttVramState);
    _subObjVram.SetState(vramState._subObjVramState);
}

void App::HandleInput()
{
    _focusManager.Update(_inputRepeater);
    Point touchPoint;
    if (_inputRepeater.Triggered(InputKey::Touch) &&
        _inputRepeater.GetCurrentTouchPoint(touchPoint))
    {
        // pen down
        if (_dialogPresenter.IsBottomSheetVisible())
        {
            _dialogPresenter.HandlePenDown(touchPoint, _focusManager);
        }
        else
        {
            _romBrowserBottomScreenView->HandlePenDown(touchPoint, _focusManager);
        }
        _lastTouchPoint = touchPoint;
    }
    else if (_inputRepeater.Released(InputKey::Touch))
    {
        // pen up
        if (_dialogPresenter.IsBottomSheetVisible())
        {
            _dialogPresenter.HandlePenUp(_lastTouchPoint, _focusManager);
        }
        else
        {
            _romBrowserBottomScreenView->HandlePenUp(_lastTouchPoint, _focusManager);
        }
    }
    else if (_inputRepeater.Current(InputKey::Touch)
        && _inputRepeater.GetCurrentTouchPoint(touchPoint))
    {
        // pen move
        if (_bottomBackground && !_dialogPresenter.IsBottomSheetVisible())
        {
            s16 windDelta = static_cast<s16>((touchPoint.x - _lastTouchPoint.x) + ((touchPoint.y - _lastTouchPoint.y) / 2));
            if (windDelta != 0)
                _bottomBackground->AddWindImpulse(windDelta);
        }
        if (_dialogPresenter.IsBottomSheetVisible())
        {
            _dialogPresenter.HandlePenMove(touchPoint, _focusManager);
        }
        else
        {
            _romBrowserBottomScreenView->HandlePenMove(touchPoint, _focusManager);
        }
        _lastTouchPoint = touchPoint;
    }
}
