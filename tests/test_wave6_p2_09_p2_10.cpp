#include "test_framework.h"
#include "host_fs.h"
#include "animation/KineticScroller.h"
#include "animation/LinearCurve.h"
#include "aura/aura_hotkeys.h"
#include "aura/aura_launch_state.h"
#include "bgm/UiSoundService.h"
#include "cheats/ICheatRepository.h"
#include "fat/AtomicFatFile.h"
#include "fat/File.h"
#include "romBrowser/IBannerRepository.h"
#include "romBrowser/ICoverRepository.h"
#include "romBrowser/IIconRepository.h"
#include "romBrowser/IRomBrowserController.h"
#include "romBrowser/RomBrowserStateMachine.h"
#include "romBrowser/SdFolder.h"
#include "romBrowser/viewModels/DisplaySettingsViewModel.h"
#include "services/loader/LoaderCaps.h"
#include "services/settings/AppSettings.h"
#include "services/settings/BackdropFxCatalog.h"
#include "services/settings/JsonAppSettingsSerializer.h"
#include "services/settings/JsonAppSettingsService.h"
#include "services/settings/ProfileService.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

UiSoundService gUiSoundService;
void UiSoundService::Initialize()
{
    _initialized = true;
    _nextChannelSlot = 0;
    _lastTickSoundTime = 0;
}
void UiSoundService::Play(UiSound)
{
    _nextChannelSlot = static_cast<u8>((_nextChannelSlot + 1) & 3);
    if (_lastTickSoundTime != 0)
        _lastTickSoundTime = 0;
}

void SharedPtrBase::ResetIntern()
{
    auto refCount = _refCount;
    _object = nullptr;
    _refCount = nullptr;
    if (!refCount)
        return;
    const u32 nextRef = refCount->refCount - 1;
    refCount->refCount = nextRef;
    if (nextRef == 0)
    {
        refCount->weakRefCount = refCount->weakRefCount + 1;
        refCount->DestructObject();
        const u32 nextWeak = refCount->weakRefCount - 1;
        refCount->weakRefCount = nextWeak;
        if (nextWeak == 0)
            delete refCount;
    }
}

u8 sys_cycleBacklightLevel(u8* outMaxLevel)
{
    if (outMaxLevel)
        *outMaxLevel = 3;
    return 0;
}

namespace
{
    class DummyCoverRepo final : public ICoverRepository
    {
    public:
        void Initialize() override { }
        FileCover* GetCoverForFile(const FileInfo&, const InternalFileInfo*) const override { return nullptr; }
    };

    class DummyIconRepo final : public IIconRepository
    {
    public:
        void Initialize() override { }
        SharedPtr<BmpFileIconData> GetIconForFile(const FileInfo&, const char*) const override { return {}; }
    };

    class DummyBannerRepo final : public IBannerRepository
    {
    public:
        void Initialize() override { }
        InternalFileInfo* GetBannerForFile(const FileInfo&, const char*) const override { return nullptr; }
    };

    class DummyCheatRepo final : public ICheatRepository
    {
    public:
        std::unique_ptr<GameCheats> GetCheatsForGame(const FastFileRef&) const override { return nullptr; }
        void UpdateEnabledCheatsForGame(const std::unique_ptr<GameCheats>&) const override { }
    };

    class TestRomBrowserController final : public IRomBrowserController
    {
    public:
        TestRomBrowserController(IAppSettingsService* settingsSvc, ProfileService* profileSvc)
            : _settingsSvc(settingsSvc)
            , _profileSvc(profileSvc)
            , _sdFolder(nullptr, 0)
        {
        }

        void NavigateUp() override { }
        void NavigateToPath(const TCHAR*) override { }
        void LaunchFile(const FileInfo&) override { }
        void ShowGameInfo(const FileInfo&) override { }
        void HideGameInfo() override { }
        void ShowCheats(const FileInfo&) override { }
        void HideCheats() override { }
        void ShowDisplaySettings() override { }
        void HideDisplaySettings() override { }
        void ShowToolsHub() override { }
        void HideToolsHub() override { }
        void ShowSearch() override { }
        void HideSearch() override { }
        void GotoSettingsScreen() override { }
        void CycleLayout() override { }
        void StepGridZoom(int) override { }
        void ToggleFavoritesView() override { }
        void ToggleRecentView() override { }
        void ToggleFavorite(const FileInfo&) override { }
        bool IsFavorite(const FileInfo&) const override { return false; }
        RomBrowserViewMode GetViewMode() const override { return RomBrowserViewMode::Filesystem; }
        const char* GetCurrentFolderPath() const override { return "/"; }
        void GetFullPathForFile(const FileInfo&, char* outPath, u32 maxLen) const override
        {
            if (outPath && maxLen > 0)
                outPath[0] = '\0';
        }

        u8 GetGameSaveSlot(const FileInfo&) const override { return 0; }
        u8 CycleGameSaveSlot(const FileInfo&) override { return 0; }
        bool BackupGameSave(const FileInfo&, char*, u32) override { return false; }
        bool GetGameCheatsEnabled(const FileInfo&) const override { return true; }
        bool ToggleGameCheats(const FileInfo&) override { return true; }
        bool IsGameGiftWrapped(const FileInfo&) const override { return false; }
        void ToggleGameGiftWrap(const FileInfo&) override { }
        bool HasGameManual(const FileInfo&) const override { return false; }
        bool OpenGameManual(const FileInfo&) override { return false; }
        void OpenGameNotes(const FileInfo*) override { }
        void OpenActivityLog() override { }
        void ShuffleThemeNow() override { }
        bool HasMultiShellSwitcher() const override { return false; }
        bool LaunchMultiShellSwitcher() override { return false; }
        void HideFile(const FileInfo&) override { }
        bool DeleteFile(const FileInfo&) override { return false; }
        void UnhideAll() override { }
        u32 GetHiddenCount() const override { return 0; }
        void SetSearchQuery(const char*) override { }
        const char* GetSearchQuery() const override { return ""; }

        const AppSettings& GetAppSettings() const override { return _settingsSvc->GetAppSettings(); }
        AppSettings& GetMutableAppSettings() override { return _settingsSvc->GetAppSettings(); }
        void SaveSettingsAsync() override
        {
            ++saveCount;
            _settingsSvc->Save();
        }
        void NotifyThemeSettingsChanged() override { ++themeNotifyCount; }
        void ShowToast(const char* text) override { lastToast = text ? text : ""; }
        const char* GetActiveToast() const override { return lastToast.c_str(); }

        const aura::UserProfile& GetActiveProfile() const override { return _profileSvc->GetActiveProfile(); }
        size_t GetProfileCount() const override { return _profileSvc->GetProfileCount(); }
        bool NextProfileRequiresPin() const override { return false; }
        const char* GetNextProfileName() const override { return _profileSvc->GetActiveProfile().displayName.c_str(); }
        const char* GetNextProfileUid() const override { return _profileSvc->GetActiveProfile().uid8.c_str(); }
        bool CycleProfile(const char*) override { return false; }
        bool SwitchProfile(const char* uid8, const char* pinAttempt) override
        {
            if (!_profileSvc->SwitchProfile(uid8, pinAttempt ? pinAttempt : ""))
                return false;
            const auto& active = _profileSvc->GetActiveProfile();
            _settingsSvc->GetAppSettings().ApplyProfileVisualOverrides(
                active.themeId.c_str(), active.backdropFxId.c_str());
            _settingsSvc->Save();
            return true;
        }
        void SyncActiveProfileVisuals() override
        {
            const auto& s = _settingsSvc->GetAppSettings();
            auto& active = _profileSvc->GetMutableActiveProfile();
            if (s.theme.GetString()[0] != '\0')
                active.themeId = s.theme.GetString();
            if (s.backdropFxId.GetString()[0] != '\0')
                active.backdropFxId = s.backdropFxId.GetString();
            _profileSvc->Save();
        }
        bool IsSharedSaveTitle(const FileInfo&) const override { return false; }
        const char* GetSharedSaveIndicator(const FileInfo&) const override { return ""; }
        u32 GetGamePlaytimeMinutes(const char*) const override { return 0; }

        void Update() override { }
        const SdFolder& GetSdFolder() const override { return _sdFolder; }
        const RomBrowserStateMachine& GetStateMachine() const override { return _sm; }
        const SharedPtr<RomBrowserViewModel>& GetRomBrowserViewModel() override { return _vm; }
        TaskQueueBase* GetIoTaskQueue() const override { return nullptr; }
        TaskQueueBase* GetBgTaskQueue() const override { return nullptr; }
        const ICoverRepository& GetCoverRepository() const override { return _coverRepo; }
        const IIconRepository& GetIconRepository() const override { return _iconRepo; }
        const IBannerRepository& GetBannerRepository() const override { return _bannerRepo; }
        const ICheatRepository& GetCheatRepository() const override { return _cheatRepo; }
        const RomBrowserDisplaySettings& GetRomBrowserDisplaySettings() const override
        {
            return _settingsSvc->GetAppSettings().romBrowserDisplaySettings;
        }
        void SetRomBrowserDisplaySettings(const RomBrowserDisplaySettings& ds) override
        {
            _settingsSvc->GetAppSettings().romBrowserDisplaySettings = ds;
        }
        const FileInfo& GetTriggerFileInfo() const override { return _trigger; }

        std::string lastToast;
        int saveCount = 0;
        int themeNotifyCount = 0;

    private:
        IAppSettingsService* _settingsSvc;
        ProfileService* _profileSvc;
        SdFolder _sdFolder;
        RomBrowserStateMachine _sm;
        SharedPtr<RomBrowserViewModel> _vm;
        DummyCoverRepo _coverRepo;
        DummyIconRepo _iconRepo;
        DummyBannerRepo _bannerRepo;
        DummyCheatRepo _cheatRepo;
        FileInfo _trigger;
    };

    void cleanEffectsRoots()
    {
        std::error_code ec;
        std::filesystem::remove_all(HostFs::ResolvePath("/_pico/effects"), ec);
        std::filesystem::remove_all(HostFs::ResolvePath("/_aura/effects"), ec);
    }

    void cleanProfileAndSettingsFiles()
    {
        std::error_code ec;
        std::filesystem::remove_all(HostFs::ResolvePath("/_aura/profiles"), ec);
        std::filesystem::remove_all(HostFs::ResolvePath("/_aura/p"), ec);
        f_unlink("/_aura/settings.json");
        f_unlink("/_aura/settings.json.part");
        f_unlink("/_aura/settings.json.bak");
        f_unlink("/_pico/settings.json");
        f_unlink("/_pico/settings.json.part");
        f_unlink("/_pico/settings.json.bak");
        f_unlink("/_aura/state/launch.json");
    }

    bool writeEffectJson(const char* dsPath, const char* body)
    {
        AtomicFatFile::EnsureParentDirectories(dsPath);
        File f;
        if (f.Open(dsPath, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
            return false;
        u32 wrote = 0;
        const u32 len = static_cast<u32>(strlen(body));
        if (f.Write(body, len, wrote) != FR_OK || wrote != len)
            return false;
        f.Sync();
        return f.Close() == FR_OK;
    }

    bool catalogHasId(const std::vector<DsBackdropFxPack>& catalog, const char* id)
    {
        for (const auto& p : catalog)
        {
            if (strcasecmp(p.id.GetString(), id) == 0)
                return true;
        }
        return false;
    }
}

TEST_CASE(Wave6, P2_09_BackdropFxRuntimeCatalogDiscoveryCyclingAndPersistence)
{
    cleanEffectsRoots();
    cleanProfileAndSettingsFiles();

    const char* oceanSilkJson = R"({
      "schemaVersion": 1,
      "id": "ocean-silk",
      "name": "Ocean Silk",
      "targets": ["ds", "n3ds"],
      "dsFallback": "silk-wave",
      "layers": [
        { "kind": "ribbons", "tiers": { "ds": { "count": 2, "secondary": 18 } } }
      ]
    })";

    const char* prismOnlyJson = R"({
      "schemaVersion": 1,
      "id": "prism-only",
      "name": "Prism Only",
      "targets": ["n3ds", "o3ds"],
      "dsFallback": "starlight-bokeh",
      "layers": [
        { "kind": "gradient" },
        { "kind": "case_refraction", "tiers": { "n3ds": { "count": 5 } } }
      ]
    })";

    const char* cyclicOnlyJson = R"({
      "schemaVersion": 1,
      "id": "cyclic-only",
      "name": "Cyclic Only",
      "targets": ["n3ds"],
      "dsFallback": "cyclic-only",
      "layers": [
        { "kind": "case_refraction" }
      ]
    })";

    const char* stagedJson = R"({
      "schemaVersion": 1,
      "id": "staged-fx",
      "name": "Staged FX",
      "targets": ["ds"],
      "layers": [ { "kind": "particles", "shape": "petal" } ]
    })";

    const char* bakJson = R"({
      "schemaVersion": 1,
      "id": "bak-fx",
      "name": "Backup FX",
      "targets": ["ds"],
      "layers": [ { "kind": "particles", "shape": "petal" } ]
    })";

    EXPECT_TRUE(writeEffectJson("/_aura/effects/ocean-silk/effect.json", oceanSilkJson));
    EXPECT_TRUE(writeEffectJson("/_pico/effects/prism-only/effect.json", prismOnlyJson));
    EXPECT_TRUE(writeEffectJson("/_pico/effects/cyclic-only/effect.json", cyclicOnlyJson));
    EXPECT_TRUE(writeEffectJson("/_pico/effects/.staging/staged-fx/effect.json", stagedJson));
    EXPECT_TRUE(writeEffectJson("/_aura/effects/ocean-silk.bak/effect.json", bakJson));

    RefreshDsBackdropFxCatalog();
    const auto& catalog = GetDsBackdropFxCatalog();

    // Built-in 4 + ocean-silk + prism-only + cyclic-only = 7; .staging and *.bak are skipped.
    EXPECT_EQ(catalog.size(), 7u);
    EXPECT_TRUE(catalogHasId(catalog, "sakura-drift"));
    EXPECT_TRUE(catalogHasId(catalog, "silk-wave"));
    EXPECT_TRUE(catalogHasId(catalog, "starlight-bokeh"));
    EXPECT_TRUE(catalogHasId(catalog, "calm"));
    EXPECT_TRUE(catalogHasId(catalog, "ocean-silk"));
    EXPECT_TRUE(catalogHasId(catalog, "prism-only"));
    EXPECT_TRUE(catalogHasId(catalog, "cyclic-only"));
    EXPECT_FALSE(catalogHasId(catalog, "staged-fx"));
    EXPECT_FALSE(catalogHasId(catalog, "bak-fx"));

    // Resolve valid DS drop-in effect
    DsBackdropFxPack matched{};
    EXPECT_EQ(
        static_cast<int>(ResolveDsBackdropFxFromCatalog("ocean-silk", false, &matched)),
        static_cast<int>(AppSettings::DsBackdropFxMode::SilkWave));
    EXPECT_STREQ(matched.id.GetString(), "ocean-silk");
    EXPECT_STREQ(matched.name.GetString(), "Ocean Silk");
    EXPECT_TRUE(matched.supportsDs);
    EXPECT_STREQ(GetDsBackdropFxDisplayName("ocean-silk", false), "Ocean Silk");

    // Resolve 3DS-only effect -> safely maps via dsFallback ("starlight-bokeh")
    EXPECT_EQ(
        static_cast<int>(ResolveDsBackdropFxFromCatalog("prism-only", false, &matched)),
        static_cast<int>(AppSettings::DsBackdropFxMode::StarlightBokeh));
    EXPECT_STREQ(matched.id.GetString(), "starlight-bokeh");
    EXPECT_STREQ(GetDsBackdropFxDisplayName("prism-only", false), "Starlight Bokeh");

    // Self-referential 3DS-only fallback resolves safely without infinite recursion
    EXPECT_EQ(
        static_cast<int>(ResolveDsBackdropFxFromCatalog("cyclic-only", false, &matched)),
        static_cast<int>(AppSettings::DsBackdropFxMode::SakuraDrift));
    EXPECT_EQ(
        static_cast<int>(ResolveDsBackdropFxFromCatalog("nonexistent-fx", false, &matched)),
        static_cast<int>(AppSettings::DsBackdropFxMode::SakuraDrift));

    // Cycle Backdrop FX through DisplaySettingsViewModel: must skip 3DS-only packs and select ocean-silk
    {
        JsonAppSettingsService settingsSvc("/_aura/settings.json");
        ProfileService profileSvc;
        EXPECT_TRUE(profileSvc.Load());
        TestRomBrowserController controller(&settingsSvc, &profileSvc);
        DisplaySettingsViewModel vm(&controller);

        bool sawOceanSilk = false;
        for (int step = 0; step < 8; ++step)
        {
            vm.CycleBackdropFx();
            const char* curId = settingsSvc.GetAppSettings().backdropFxId.GetString();
            EXPECT_NE(strcasecmp(curId, "prism-only"), 0);
            EXPECT_NE(strcasecmp(curId, "cyclic-only"), 0);
            if (strcasecmp(curId, "ocean-silk") == 0)
            {
                sawOceanSilk = true;
                EXPECT_STREQ(controller.lastToast.c_str(), "Backdrop: Ocean Silk");
                break;
            }
        }
        EXPECT_TRUE(sawOceanSilk);

        // Persist explicitly through JsonAppSettingsSerializer as well
        JsonAppSettingsSerializer ser;
        ser.Serialize(&settingsSvc.GetAppSettings(), "/_aura/settings.json");
    }

    // Simulated reboot: refresh catalog and reload settings from disk
    RefreshDsBackdropFxCatalog();
    JsonAppSettingsService rebootedSettings("/_aura/settings.json");
    EXPECT_STREQ(rebootedSettings.GetAppSettings().backdropFxId.GetString(), "ocean-silk");
    EXPECT_EQ(
        static_cast<int>(ResolveDsBackdropFxFromCatalog(
            rebootedSettings.GetAppSettings().backdropFxId.GetString(),
            rebootedSettings.GetAppSettings().reducedMotion,
            &matched)),
        static_cast<int>(AppSettings::DsBackdropFxMode::SilkWave));
    EXPECT_STREQ(matched.name.GetString(), "Ocean Silk");

    cleanEffectsRoots();
    cleanProfileAndSettingsFiles();
}

TEST_CASE(Wave6, P2_10_SingleAuthoritativeReducedMotionAcrossRebootProfileSwitchCycleAndReturn)
{
    cleanEffectsRoots();
    cleanProfileAndSettingsFiles();

    RefreshDsBackdropFxCatalog();

    // 1. Seed owner + secondary profile ("alice") whose backdropFxId is "sakura-drift"
    ProfileService seedProfiles;
    EXPECT_TRUE(seedProfiles.Load());
    aura::UserProfile alice{};
    EXPECT_TRUE(seedProfiles.CreateProfile("Alice", 2, "", &alice));
    if (auto* mutableAlice = seedProfiles.FindMutableProfile(alice.uid8))
    {
        mutableAlice->themeId = "midnight-ocean";
        mutableAlice->backdropFxId = "sakura-drift";
    }
    EXPECT_TRUE(seedProfiles.Save());

    // 2. Enable reducedMotion via DisplaySettingsViewModel and persist across reboot
    {
        JsonAppSettingsService settingsSvc("/_aura/settings.json");
        ProfileService profileSvc;
        EXPECT_TRUE(profileSvc.Load());
        TestRomBrowserController controller(&settingsSvc, &profileSvc);
        DisplaySettingsViewModel vm(&controller);

        settingsSvc.GetAppSettings().backdropFxId = "silk-wave";
        EXPECT_FALSE(settingsSvc.GetAppSettings().reducedMotion);

        vm.ToggleReducedMotion();
        EXPECT_TRUE(settingsSvc.GetAppSettings().reducedMotion);
        EXPECT_STREQ(controller.lastToast.c_str(), "Reduced Motion: ON");
        EXPECT_EQ(
            static_cast<int>(ResolveDsBackdropFxFromCatalog(
                settingsSvc.GetAppSettings().backdropFxId.GetString(),
                settingsSvc.GetAppSettings().reducedMotion)),
            static_cast<int>(AppSettings::DsBackdropFxMode::Calm));
        EXPECT_STREQ(
            GetDsBackdropFxDisplayName(
                settingsSvc.GetAppSettings().backdropFxId.GetString(),
                settingsSvc.GetAppSettings().reducedMotion),
            "Calm");
    }

    // 3. Simulated reboot -> reducedMotion stays true & FX resolves to Calm
    {
        JsonAppSettingsService rebootSvc("/_aura/settings.json");
        EXPECT_TRUE(rebootSvc.GetAppSettings().reducedMotion);
        EXPECT_STREQ(rebootSvc.GetAppSettings().backdropFxId.GetString(), "silk-wave");
        EXPECT_EQ(
            static_cast<int>(ResolveDsBackdropFxFromCatalog(
                rebootSvc.GetAppSettings().backdropFxId.GetString(),
                rebootSvc.GetAppSettings().reducedMotion)),
            static_cast<int>(AppSettings::DsBackdropFxMode::Calm));

        // 4. Switch to Alice whose profile specifies backdropFxId = "sakura-drift"
        ProfileService profileSvc;
        EXPECT_TRUE(profileSvc.Load());
        TestRomBrowserController controller(&rebootSvc, &profileSvc);
        EXPECT_TRUE(controller.SwitchProfile(alice.uid8.c_str(), ""));

        EXPECT_STREQ(rebootSvc.GetAppSettings().theme.GetString(), "midnight-ocean");
        EXPECT_STREQ(rebootSvc.GetAppSettings().backdropFxId.GetString(), "sakura-drift");
        EXPECT_TRUE(rebootSvc.GetAppSettings().reducedMotion);
        EXPECT_EQ(
            static_cast<int>(ResolveDsBackdropFxFromCatalog(
                rebootSvc.GetAppSettings().backdropFxId.GetString(),
                rebootSvc.GetAppSettings().reducedMotion)),
            static_cast<int>(AppSettings::DsBackdropFxMode::Calm));

        // 5. Cycle Backdrop FX while reducedMotion == true -> advances backdropFxId, preserves reducedMotion, shows notice toast
        DisplaySettingsViewModel vm(&controller);
        vm.CycleBackdropFx();
        EXPECT_STREQ(rebootSvc.GetAppSettings().backdropFxId.GetString(), "silk-wave");
        EXPECT_TRUE(rebootSvc.GetAppSettings().reducedMotion);
        EXPECT_STREQ(controller.lastToast.c_str(), "Saved FX (Reduced Motion ON)");
        EXPECT_EQ(
            static_cast<int>(ResolveDsBackdropFxFromCatalog(
                rebootSvc.GetAppSettings().backdropFxId.GetString(),
                rebootSvc.GetAppSettings().reducedMotion)),
            static_cast<int>(AppSettings::DsBackdropFxMode::Calm));
    }

    // 6. Simulate launching a title and returning from title (launch.json consumed on boot + profile reloaded)
    char savePath[256]{};
    char err[64]{};
    EXPECT_TRUE(PreparePicoLoaderNdsLaunch(
        alice.uid8.c_str(), false, "/roms/nds/Mario Kart DS.nds", "AMCE", nullptr,
        AURA_DEFAULT_QUICK_RETURN, 0, 0, savePath, sizeof(savePath), err, sizeof(err)));

    EXPECT_TRUE(ConsumeLaunchStateAndCreditPlaytime(3600u, nullptr));

    JsonAppSettingsService postTitleSvc("/_aura/settings.json");
    ProfileService postTitleProfiles;
    EXPECT_TRUE(postTitleProfiles.Load());
    postTitleSvc.GetAppSettings().ApplyProfileVisualOverrides(
        postTitleProfiles.GetActiveProfile().themeId.c_str(),
        postTitleProfiles.GetActiveProfile().backdropFxId.c_str());

    EXPECT_TRUE(postTitleSvc.GetAppSettings().reducedMotion);
    EXPECT_EQ(
        static_cast<int>(ResolveDsBackdropFxFromCatalog(
            postTitleSvc.GetAppSettings().backdropFxId.GetString(),
            postTitleSvc.GetAppSettings().reducedMotion)),
        static_cast<int>(AppSettings::DsBackdropFxMode::Calm));

    // 7. KineticScroller honors reducedMotion (zero flick coasting & instant AnimateTo)
    KineticScroller scroller;
    scroller.SetBounds(0, 1000);
    scroller.SetReducedMotion(true);
    scroller.BeginDrag(0);
    scroller.UpdateDrag(40);
    scroller.UpdateDrag(80);
    scroller.EndDrag();
    EXPECT_FALSE(scroller.IsCoasting());
    EXPECT_FALSE(scroller.IsMoving());

    LinearCurve linear;
    scroller.AnimateTo(500, 20, &linear);
    EXPECT_FALSE(scroller.IsMoving());
    EXPECT_EQ(scroller.GetValue(), 500);

    cleanEffectsRoots();
    cleanProfileAndSettingsFiles();
}
