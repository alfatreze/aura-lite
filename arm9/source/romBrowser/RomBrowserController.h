#pragma once
#include <memory>
#include "core/SharedPtr.h"
#include "SdFolder.h"
#include "viewModels/RomBrowserViewModel.h"
#include "RomBrowserStateMachine.h"
#include "core/task/TaskQueue.h"
#include "IRomBrowserController.h"
#include "CoverRepository.h"
#include "IconRepository.h"
#include "BannerRepository.h"
#include "FileType/ExtensionFileTypeProvider.h"
#include "services/settings/IAppSettingsService.h"
#include "services/settings/ProfileService.h"
#include "cheats/ICheatRepository.h"

class RomBrowserController : public IRomBrowserController
{
public:
    RomBrowserController(IAppSettingsService* appSettingsService,
        TaskQueueBase* ioTaskQueue, TaskQueueBase* bgTaskQueue);

    void NavigateUp() override;
    void NavigateToPath(const TCHAR* name) override;
    void LaunchFile(const FileInfo& fileInfo) override;
    void ShowGameInfo(const FileInfo& fileInfo) override;
    void HideGameInfo() override;
    void ShowCheats(const FileInfo& fileInfo) override;
    void HideCheats() override;
    void ShowDisplaySettings() override;
    void HideDisplaySettings() override;
    void ShowToolsHub() override;
    void HideToolsHub() override;
    void ShowSearch() override;
    void HideSearch() override;
    void GotoSettingsScreen() override;
    void CycleLayout() override;
    void StepGridZoom(int delta) override;
    void ToggleFavoritesView() override;
    void ToggleRecentView() override;
    void ToggleFavorite(const FileInfo& fileInfo) override;
    bool IsFavorite(const FileInfo& fileInfo) const override;
    RomBrowserViewMode GetViewMode() const override { return _viewMode; }
    const char* GetCurrentFolderPath() const override { return _currentFolderPath; }
    void GetFullPathForFile(const FileInfo& fileInfo, char* outPath, u32 maxLen) const override;

    u8 GetGameSaveSlot(const FileInfo& fileInfo) const override;
    u8 CycleGameSaveSlot(const FileInfo& fileInfo) override;
    bool BackupGameSave(const FileInfo& fileInfo, char* outStatus, u32 maxLen) override;
    bool GetGameCheatsEnabled(const FileInfo& fileInfo) const override;
    bool ToggleGameCheats(const FileInfo& fileInfo) override;
    bool IsGameGiftWrapped(const FileInfo& fileInfo) const override;
    void ToggleGameGiftWrap(const FileInfo& fileInfo) override;
    bool HasGameManual(const FileInfo& fileInfo) const override;
    bool OpenGameManual(const FileInfo& fileInfo) override;
    void OpenGameNotes(const FileInfo* contextFile = nullptr) override;
    void OpenActivityLog() override;
    void ShuffleThemeNow() override;
    bool HasMultiShellSwitcher() const override;
    bool LaunchMultiShellSwitcher() override;
    void HideFile(const FileInfo& fileInfo) override;
    bool DeleteFile(const FileInfo& fileInfo) override;
    void UnhideAll() override;
    u32 GetHiddenCount() const override;
    void SetSearchQuery(const char* query) override;
    const char* GetSearchQuery() const override { return _searchQuery; }

    const AppSettings& GetAppSettings() const override { return _appSettingsService->GetAppSettings(); }
    AppSettings& GetMutableAppSettings() override { return _appSettingsService->GetAppSettings(); }
    void SaveSettingsAsync() override;
    void NotifyThemeSettingsChanged() override { _themeUpdatePending = true; }
    void ShowToast(const char* text) override;
    const char* GetActiveToast() const override { return _toastFrames > 0 ? _toastText : ""; }

    void LoadActiveProfileOnBoot();
    ProfileService& GetProfileService() { return _profileService; }
    const ProfileService& GetProfileService() const { return _profileService; }
    const aura::UserProfile& GetActiveProfile() const override { return _profileService.GetActiveProfile(); }
    size_t GetProfileCount() const override { return _profileService.GetProfileCount(); }
    bool NextProfileRequiresPin() const override;
    const char* GetNextProfileName() const override;
    const char* GetNextProfileUid() const override;
    bool CycleProfile(const char* pinAttempt = "") override;
    bool SwitchProfile(const char* uid8, const char* pinAttempt = "") override;
    void SyncActiveProfileVisuals() override;
    bool IsSharedSaveTitle(const FileInfo& fileInfo) const override;
    const char* GetSharedSaveIndicator(const FileInfo& fileInfo) const override;
    u32 GetGamePlaytimeMinutes(const char* gameCode) const override;
    bool ConsumeThemeUpdatePending()
    {
        bool pending = _themeUpdatePending;
        _themeUpdatePending = false;
        return pending;
    }
    bool ConsumeUnwrapBurstPending()
    {
        bool pending = _unwrapBurstPending;
        _unwrapBurstPending = false;
        return pending;
    }

    bool TryQuickBootLastGame();

    void Update() override;

    const SdFolder& GetSdFolder() const override { return *_sdFolder; }

    const RomBrowserStateMachine& GetStateMachine() const override { return _stateMachine; }

    const SharedPtr<RomBrowserViewModel>& GetRomBrowserViewModel() override { return _romBrowserViewModel; }

    TaskQueueBase* GetIoTaskQueue() const override { return _ioTaskQueue; }
    TaskQueueBase* GetBgTaskQueue() const override { return _bgTaskQueue; }
    const ICoverRepository& GetCoverRepository() const override { return *_coverRepository; }
    const IIconRepository& GetIconRepository() const override { return *_iconRepository; }
    const IBannerRepository& GetBannerRepository() const override { return *_bannerRepository; }
    const ICheatRepository& GetCheatRepository() const override { return *_cheatRepository; }

    void SetRomBrowserDisplaySettings(const RomBrowserDisplaySettings& romBrowserDisplaySettings) override;

    const RomBrowserDisplaySettings& GetRomBrowserDisplaySettings() const override
    {
        return _appSettingsService->GetAppSettings().romBrowserDisplaySettings;
    }

    virtual const FileInfo& GetTriggerFileInfo() const override { return _triggerFileInfo; }

private:
    IAppSettingsService* _appSettingsService;
    TaskQueueBase* _ioTaskQueue;
    TaskQueueBase* _bgTaskQueue;

    std::unique_ptr<SdFolder> _sdFolder;
    SharedPtr<RomBrowserViewModel> _romBrowserViewModel;
    std::unique_ptr<SdFolder> _newSdFolder;
    RomBrowserStateMachine _stateMachine;
    TCHAR _navigatePath[256] = "";
    TCHAR* _navigateFileName = nullptr;
    TCHAR _currentFolderPath[256] = "/";
    TCHAR _lastFilesystemDir[256] = "/";
    char _searchQuery[40] = "";
    char _toastText[40] = "";
    u16 _toastFrames = 0;
    RomBrowserViewMode _viewMode = RomBrowserViewMode::Filesystem;
    RomBrowserViewMode _pendingViewMode = RomBrowserViewMode::Filesystem;
    FileInfo _triggerFileInfo;
    QueueTask<void> _navigateTask;
    bool _saveSettingsPending = false;
    bool _themeUpdatePending = false;
    bool _unwrapBurstPending = false;
    bool _unwrapPendingCommit = false;
    u8 _unwrapDelayFrames = 0;
    FileInfo _unwrapTargetFile;
    bool _launchFailedPending = false;
    RomBrowserStateTrigger _pendingPostCloseTrigger = RomBrowserStateTrigger::None;
    std::unique_ptr<CoverRepository> _coverRepository;
    std::unique_ptr<IconRepository> _iconRepository;
    std::unique_ptr<BannerRepository> _bannerRepository;
    ExtensionFileTypeProvider _fileTypeProvider;
    std::unique_ptr<ICheatRepository> _cheatRepository;
    ProfileService _profileService;
    std::vector<String<char, 256>> _removedProfileFavorites;
    bool _activeFavoritesBlocked = false;
    u32 _favoritesGeneration = 0;

    void HandleTrigger();
    void HandleNavigateTrigger();
    void HandleFolderLoadDoneTrigger();
    void HandleLaunchTrigger();
    void HandleChangeDisplayModeTrigger();
    void HandleGotoSettingsScreenTrigger();
    void RecordRecentFile(const char* fullPath);
    void RemovePathFromList(std::vector<String<char, 256>>& list, const char* fullPath);
    void UpdateLastUsedFilepath(const char* gameCode);
    void SaveActiveProfileFavoritesAsync();
    void ApplyProfileToSettings(const aura::UserProfile& profile, bool loadFavorites);
    bool TryResolveManualPath(const FileInfo& fileInfo, char* outManualPath, u32 maxLen) const;
    void SetPicoLoaderParams();
    void LoadCheats() const;
};
