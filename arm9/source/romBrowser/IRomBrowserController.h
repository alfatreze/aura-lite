#pragma once
#include "core/SharedPtr.h"
#include "services/settings/AppSettings.h"
#include "services/settings/ProfileService.h"

class SdFolder;
class RomBrowserStateMachine;
class RomBrowserViewModel;
class FileInfo;
class TaskQueueBase;
class ICoverRepository;
class IIconRepository;
class IBannerRepository;
class ICheatRepository;

enum class RomBrowserViewMode
{
    Filesystem,
    Favorites,
    Recent
};

class IRomBrowserController
{
public:
    virtual ~IRomBrowserController() = 0;

    virtual void NavigateUp() = 0;
    virtual void NavigateToPath(const TCHAR* name) = 0;
    virtual void LaunchFile(const FileInfo& fileInfo) = 0;
    virtual void ShowGameInfo(const FileInfo& fileInfo) = 0;
    virtual void HideGameInfo() = 0;
    virtual void ShowCheats(const FileInfo& fileInfo) = 0;
    virtual void HideCheats() = 0;
    virtual void ShowDisplaySettings() = 0;
    virtual void HideDisplaySettings() = 0;
    virtual void ShowToolsHub() = 0;
    virtual void HideToolsHub() = 0;
    virtual void ShowSearch() = 0;
    virtual void HideSearch() = 0;
    virtual void GotoSettingsScreen() = 0;
    virtual void CycleLayout() = 0;
    virtual void StepGridZoom(int delta) = 0;
    virtual void ToggleFavoritesView() = 0;
    virtual void ToggleRecentView() = 0;
    virtual void ToggleFavorite(const FileInfo& fileInfo) = 0;
    virtual bool IsFavorite(const FileInfo& fileInfo) const = 0;
    virtual RomBrowserViewMode GetViewMode() const = 0;
    virtual const char* GetCurrentFolderPath() const = 0;
    virtual void GetFullPathForFile(const FileInfo& fileInfo, char* outPath, u32 maxLen) const = 0;

    // Multi-slot saves, backups, per-game cheats, hide/delete, search, and live customization
    virtual u8 GetGameSaveSlot(const FileInfo& fileInfo) const = 0;
    virtual u8 CycleGameSaveSlot(const FileInfo& fileInfo) = 0;
    virtual bool BackupGameSave(const FileInfo& fileInfo, char* outStatus, u32 maxLen) = 0;
    virtual bool GetGameCheatsEnabled(const FileInfo& fileInfo) const = 0;
    virtual bool ToggleGameCheats(const FileInfo& fileInfo) = 0;
    virtual bool IsGameGiftWrapped(const FileInfo& fileInfo) const = 0;
    virtual void ToggleGameGiftWrap(const FileInfo& fileInfo) = 0;
    virtual bool HasGameManual(const FileInfo& fileInfo) const = 0;
    virtual bool OpenGameManual(const FileInfo& fileInfo) = 0;
    virtual void OpenGameNotes(const FileInfo* contextFile = nullptr) = 0;
    virtual void OpenActivityLog() = 0;
    virtual void ShuffleThemeNow() = 0;
    virtual bool HasMultiShellSwitcher() const = 0;
    virtual bool LaunchMultiShellSwitcher() = 0;
    virtual void HideFile(const FileInfo& fileInfo) = 0;
    virtual bool DeleteFile(const FileInfo& fileInfo) = 0;
    virtual void UnhideAll() = 0;
    virtual u32 GetHiddenCount() const = 0;
    virtual void SetSearchQuery(const char* query) = 0;
    virtual const char* GetSearchQuery() const = 0;

    virtual const AppSettings& GetAppSettings() const = 0;
    virtual AppSettings& GetMutableAppSettings() = 0;
    virtual void SaveSettingsAsync() = 0;
    virtual void NotifyThemeSettingsChanged() = 0;
    virtual void ShowToast(const char* text) = 0;
    virtual const char* GetActiveToast() const = 0;

    virtual const aura::UserProfile& GetActiveProfile() const = 0;
    virtual size_t GetProfileCount() const = 0;
    virtual bool NextProfileRequiresPin() const = 0;
    virtual const char* GetNextProfileName() const = 0;
    virtual const char* GetNextProfileUid() const = 0;
    virtual bool CycleProfile(const char* pinAttempt = "") = 0;
    virtual bool SwitchProfile(const char* uid8, const char* pinAttempt = "") = 0;
    virtual void SyncActiveProfileVisuals() = 0;
    virtual bool IsSharedSaveTitle(const FileInfo& fileInfo) const = 0;
    virtual const char* GetSharedSaveIndicator(const FileInfo& fileInfo) const = 0;
    virtual u32 GetGamePlaytimeMinutes(const char* gameCode) const = 0;

    virtual void Update() = 0;

    virtual const SdFolder& GetSdFolder() const = 0;

    virtual const RomBrowserStateMachine& GetStateMachine() const = 0;

    virtual const SharedPtr<RomBrowserViewModel>& GetRomBrowserViewModel() = 0;

    virtual TaskQueueBase* GetIoTaskQueue() const = 0;
    virtual TaskQueueBase* GetBgTaskQueue() const = 0;
    virtual const ICoverRepository& GetCoverRepository() const = 0;
    virtual const IIconRepository& GetIconRepository() const = 0;
    virtual const IBannerRepository& GetBannerRepository() const = 0;
    virtual const ICheatRepository& GetCheatRepository() const = 0;

    virtual const RomBrowserDisplaySettings& GetRomBrowserDisplaySettings() const = 0;

    virtual void SetRomBrowserDisplaySettings(
        const RomBrowserDisplaySettings& romBrowserDisplaySettings) = 0;

    virtual const FileInfo& GetTriggerFileInfo() const = 0;
};

inline IRomBrowserController::~IRomBrowserController() { }
