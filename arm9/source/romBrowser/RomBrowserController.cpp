#include "common.h"
#include <algorithm>
#include <array>
#include <string.h>
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "LumenLaunch.h"
#include "fat/Directory.h"
#include "fat/File.h"
#include "rtcIpc.h"
#include "bgm/UiSoundService.h"
#include "picoLoaderBootstrap.h"
#include "PicoLoaderProcess.h"
#include "settings/SettingsProcess.h"
#include "FileType/ExtensionFileTypeProvider.h"
#include "FileType/FileType.h"
#include "FileType/Nds/NdsFileType.h"
#include "FileType/Text/TextFileType.h"
#include "FileType/Image/ImageFileType.h"
#include "viewer/ViewerRequest.h"
#include "viewer/TextViewerProcess.h"
#include "viewer/ImageViewerProcess.h"
#include "viewer/GameNotesProcess.h"
#include "viewer/ActivityLogProcess.h"
#include "themes/sakura/SakuraColorPalette.h"
#include "SdFolderFactory.h"
#include "SaveSlotManager.h"
#include "services/settings/IAppSettingsService.h"
#include "cheats/UsrCheatRepositoryFactory.h"
#include "cheats/EmptyCheatRepository.h"
#include "cheats/PicoLoaderCheatDataFactory.h"
#include "aura/aura_hotkeys.h"
#include "aura/aura_resolve_save.h"
#include "aura/aura_launch_state.h"
#include "services/loader/LoaderCaps.h"
#include "services/loader/ProfileActivity.h"
#include "RomBrowserController.h"

static void readNdsGameCode4(const char* romPath, char outCode[5])
{
    char raw[5]{};
    File f;
    if (romPath && f.Open(romPath, FA_READ | FA_OPEN_EXISTING) == FR_OK)
    {
        if (f.Seek(0xC) == FR_OK)
        {
            f.ReadExact(raw, 4);
        }
        f.Close();
    }
    aura_sanitize_gamecode4(raw, outCode);
}

RomBrowserController::RomBrowserController(
    IAppSettingsService* appSettingsService, TaskQueueBase* ioTaskQueue,
    TaskQueueBase* bgTaskQueue)
    : _appSettingsService(appSettingsService)
    , _ioTaskQueue(ioTaskQueue), _bgTaskQueue(bgTaskQueue)
    , _fileTypeProvider(appSettingsService->GetAppSettings()) { }

void RomBrowserController::NavigateUp()
{
    _searchQuery[0] = 0;
    if (_viewMode != RomBrowserViewMode::Filesystem)
    {
        NavigateToPath(_lastFilesystemDir);
        return;
    }
    NavigateToPath("..");
}

void RomBrowserController::NavigateToPath(const TCHAR* name)
{
    _searchQuery[0] = 0;
    _pendingViewMode = RomBrowserViewMode::Filesystem;
    StringUtil::Copy(_navigatePath, name, sizeof(_navigatePath) / sizeof(_navigatePath[0]));
    _stateMachine.Fire(RomBrowserStateTrigger::Navigate);
}

void RomBrowserController::LaunchFile(const FileInfo& fileInfo)
{
    if (IsGameGiftWrapped(fileInfo))
    {
        _unwrapTargetFile = FileInfo(fileInfo);
        _unwrapPendingCommit = true;
        _unwrapDelayFrames = 14; // Beat 1: anticipation shake & sparkle buildup
        gUiSoundService.Play(UiSound::ScrollTick);
        ShowToast("Unwrapping Gift...");

        auto state = _stateMachine.GetCurrentState();
        if (state == RomBrowserState::GameInfo)
        {
            _stateMachine.Fire(RomBrowserStateTrigger::HideGameInfo);
        }
        return;
    }

    _triggerFileInfo = FileInfo(fileInfo);
    _stateMachine.Fire(RomBrowserStateTrigger::Launch);
}

void RomBrowserController::ShowGameInfo(const FileInfo& fileInfo)
{
    _triggerFileInfo = FileInfo(fileInfo);
    _stateMachine.Fire(RomBrowserStateTrigger::ShowGameInfo);
}

void RomBrowserController::HideGameInfo()
{
    _stateMachine.Fire(RomBrowserStateTrigger::HideGameInfo);
}

void RomBrowserController::ShowCheats(const FileInfo& fileInfo)
{
    _triggerFileInfo = FileInfo(fileInfo);
    _stateMachine.Fire(RomBrowserStateTrigger::ShowCheats);
}

void RomBrowserController::HideCheats()
{
    _stateMachine.Fire(RomBrowserStateTrigger::HideCheats);
}

void RomBrowserController::ShowDisplaySettings()
{
    if (_appSettingsService->GetAppSettings().kioskMode)
    {
        gUiSoundService.Play(UiSound::Cancel);
        ShowToast("Locked: L+R+START");
        return;
    }
    _stateMachine.Fire(RomBrowserStateTrigger::ShowDisplaySettings);
}

void RomBrowserController::HideDisplaySettings()
{
    if (_saveSettingsPending)
    {
        _saveSettingsPending = false;
        SaveSettingsAsync();
    }
    _stateMachine.Fire(RomBrowserStateTrigger::HideDisplaySettings);
}

void RomBrowserController::ShowToolsHub()
{
    if (_appSettingsService->GetAppSettings().kioskMode)
    {
        gUiSoundService.Play(UiSound::Cancel);
        ShowToast("Locked: L+R+START");
        return;
    }
    _stateMachine.Fire(RomBrowserStateTrigger::ShowToolsHub);
}

void RomBrowserController::HideToolsHub()
{
    _stateMachine.Fire(RomBrowserStateTrigger::HideToolsHub);
}

void RomBrowserController::ShowSearch()
{
    _stateMachine.Fire(RomBrowserStateTrigger::ShowSearch);
}

void RomBrowserController::HideSearch()
{
    _stateMachine.Fire(RomBrowserStateTrigger::HideSearch);
}

void RomBrowserController::GotoSettingsScreen()
{
    if (_appSettingsService->GetAppSettings().kioskMode)
    {
        gUiSoundService.Play(UiSound::Cancel);
        ShowToast("Locked: L+R+START");
        return;
    }
    _stateMachine.Fire(RomBrowserStateTrigger::GotoSettingsScreen);
}

void RomBrowserController::SaveSettingsAsync()
{
    _ioTaskQueue->Enqueue([this] (const vu8&)
    {
        _appSettingsService->Save();
        return TaskResult<void>::Completed();
    });
}

void RomBrowserController::SaveActiveProfileFavoritesAsync()
{
    if (_activeFavoritesBlocked)
        return;

    // Keep queued tasks small on the DS. Read all three fields together under
    // the same guard as profile switches, and discard work for an old player.
    const u32 generation = _favoritesGeneration;
    _ioTaskQueue->Enqueue([this, generation] (const vu8&)
    {
        AppSettingsGuard lock(_appSettingsService);
        if (generation == _favoritesGeneration &&
            _profileService.SaveProfileFavoritesMerged(_profileService.GetActiveProfile().uid8,
                _appSettingsService->GetAppSettings().favorites, _removedProfileFavorites))
        {
            _removedProfileFavorites.clear();
        }
        return TaskResult<void>::Completed();
    });
}

void RomBrowserController::ApplyProfileToSettings(const aura::UserProfile& profile, bool loadFavorites)
{
    ProfileActivity activity;
    // A failed read intentionally gives this player an empty view.
    LoadProfileActivity(profile.uid8.c_str(), activity);
    {
        AppSettingsGuard lock(_appSettingsService);
        auto& settings = _appSettingsService->GetAppSettings();
        ApplyProfilePlayCounts(activity, settings);
        settings.ApplyProfileVisualOverrides(profile.themeId.c_str(), profile.backdropFxId.c_str());
        if (loadFavorites)
        {
            _removedProfileFavorites.clear();
            _activeFavoritesBlocked = false;
            const ProfileFavoritesLoadStatus favStatus =
                _profileService.LoadProfileFavoritesDetailed(profile.uid8, settings.favorites);
            if (favStatus == ProfileFavoritesLoadStatus::Missing)
            {
                if (profile.isOwner)
                {
                    _profileService.SaveProfileFavorites(profile.uid8, settings.favorites);
                }
                else
                {
                    settings.favorites.clear();
                }
            }
            else if (favStatus == ProfileFavoritesLoadStatus::CorruptOrIoError)
            {
                settings.favorites.clear();
                _activeFavoritesBlocked = true;
            }
        }
    }
    pload_setGameLanguage(profile.languageOverride);
}

void RomBrowserController::LoadActiveProfileOnBoot()
{
    _profileService.Load();
    if (_profileService.WasAutoSeeded())
    {
        AppSettingsGuard lock(_appSettingsService);
        const auto& settings = _appSettingsService->GetAppSettings();
        auto& owner = _profileService.GetMutableActiveProfile();
        if (settings.theme.GetString()[0] != '\0')
            owner.themeId = settings.theme.GetString();
        if (settings.backdropFxId.GetString()[0] != '\0')
            owner.backdropFxId = settings.backdropFxId.GetString();
        _profileService.Save();
        _profileService.SaveProfileFavorites(owner.uid8, settings.favorites);
    }
    ApplyProfileToSettings(_profileService.GetActiveProfile(), true);
}

bool RomBrowserController::NextProfileRequiresPin() const
{
    const aura::UserProfile* next = _profileService.PeekNextProfile();
    return next != nullptr && !next->pinCombo.empty();
}

const char* RomBrowserController::GetNextProfileName() const
{
    const aura::UserProfile* next = _profileService.PeekNextProfile();
    return next ? next->displayName.c_str() : _profileService.GetActiveProfile().displayName.c_str();
}

const char* RomBrowserController::GetNextProfileUid() const
{
    const aura::UserProfile* next = _profileService.PeekNextProfile();
    return next ? next->uid8.c_str() : _profileService.GetActiveProfile().uid8.c_str();
}

bool RomBrowserController::CycleProfile(const char* pinAttempt)
{
    const aura::UserProfile* next = _profileService.PeekNextProfile();
    if (!next)
    {
        ShowToast("Only 1 profile");
        return false;
    }
    return SwitchProfile(next->uid8.c_str(), pinAttempt);
}

bool RomBrowserController::SwitchProfile(const char* uid8, const char* pinAttempt)
{
    if (!uid8 || uid8[0] == '\0')
        return false;

    const auto* target = _profileService.FindProfile(uid8);
    const char* attempt = pinAttempt ? pinAttempt : "";
    if (!target || !aura::VerifyKidLockPin(*target, attempt))
    {
        ShowToast(!target ? "Profile missing" : (attempt[0] ? "Wrong PIN" : "PIN required"));
        gUiSoundService.Play(UiSound::Cancel);
        return false;
    }

    {
        AppSettingsGuard lock(_appSettingsService);
        if (!_activeFavoritesBlocked &&
            !_profileService.SaveProfileFavoritesMerged(_profileService.GetActiveProfile().uid8,
                _appSettingsService->GetAppSettings().favorites, _removedProfileFavorites))
        {
            ShowToast("Could not save favorites");
            gUiSoundService.Play(UiSound::Cancel);
            return false;
        }
        if (!_profileService.SwitchProfile(uid8, attempt))
        {
            ShowToast("Profile switch failed");
            gUiSoundService.Play(UiSound::Cancel);
            return false;
        }
        ++_favoritesGeneration;
    }

    const auto& next = _profileService.GetActiveProfile();
    ApplyProfileToSettings(next, true);
    SaveSettingsAsync();
    NotifyThemeSettingsChanged();

    if (_viewMode == RomBrowserViewMode::Favorites)
    {
        _pendingViewMode = RomBrowserViewMode::Favorites;
        _stateMachine.Fire(RomBrowserStateTrigger::Navigate);
    }

    char msg[40]{};
    mini_snprintf(msg, sizeof(msg), "Profile: %s", next.displayName.c_str());
    ShowToast(msg);
    gUiSoundService.Play(UiSound::Confirm);
    return true;
}

void RomBrowserController::SyncActiveProfileVisuals()
{
    {
        AppSettingsGuard lock(_appSettingsService);
        const auto& settings = _appSettingsService->GetAppSettings();
        auto& active = _profileService.GetMutableActiveProfile();
        if (settings.theme.GetString()[0] != '\0')
            active.themeId = settings.theme.GetString();
        if (settings.backdropFxId.GetString()[0] != '\0')
            active.backdropFxId = settings.backdropFxId.GetString();
    }
    _ioTaskQueue->Enqueue([this] (const vu8&)
    {
        AppSettingsGuard lock(_appSettingsService);
        _profileService.Save();
        return TaskResult<void>::Completed();
    });
}

bool RomBrowserController::IsSharedSaveTitle(const FileInfo& fileInfo) const
{
    if (fileInfo.GetFileType()->GetClassification() == FileTypeClassification::Folder)
        return false;
    const bool isNdsRom = (fileInfo.GetFileType() == &NdsFileType::sInstance);
    if (!isNdsRom)
        return true;
    char fullPath[256]{};
    GetFullPathForFile(fileInfo, fullPath, sizeof(fullPath));
    return ProfileService::InspectRomSharedSaveStatus(fullPath, true).isSharedSave;
}

const char* RomBrowserController::GetSharedSaveIndicator(const FileInfo& fileInfo) const
{
    return ProfileService::GetSharedSaveIndicatorLabel(IsSharedSaveTitle(fileInfo));
}

u32 RomBrowserController::GetGamePlaytimeMinutes(const char* gameCode) const
{
    if (!gameCode || gameCode[0] == '\0')
        return 0;
    char code4[5]{};
    StringUtil::CopyGameCode4(code4, gameCode, sizeof(code4));
    return LoadRasalopaPlaytimeTotalForProfile(_profileService.GetActiveProfile().uid8.c_str(), code4);
}

void RomBrowserController::ShowToast(const char* text)
{
    StringUtil::Copy(_toastText, text ? text : "", sizeof(_toastText));
    _toastFrames = (_toastText[0] != 0) ? 95 : 0;
}

void RomBrowserController::CycleLayout()
{
    auto settings = GetRomBrowserDisplaySettings();
    const char* layoutToast = "Layout: Banner List";
    switch (settings.layout)
    {
        case RomBrowserLayout::BannerList:
            settings.layout = RomBrowserLayout::VerticalIconGrid;
            layoutToast = "Layout: Vertical Grid";
            break;
        case RomBrowserLayout::VerticalIconGrid:
            settings.layout = RomBrowserLayout::HorizontalIconGrid;
            layoutToast = "Layout: Horizontal Grid";
            break;
        case RomBrowserLayout::HorizontalIconGrid:
            settings.layout = RomBrowserLayout::CoverFlow;
            layoutToast = "Layout: CoverFlow";
            break;
        case RomBrowserLayout::CoverFlow:
        default:
            settings.layout = RomBrowserLayout::BannerList;
            layoutToast = "Layout: Banner List";
            break;
    }
    {
        AppSettingsGuard lock(_appSettingsService);
        _appSettingsService->GetAppSettings().romBrowserDisplaySettings = settings;
    }
    SaveSettingsAsync();
    SaveActiveProfileFavoritesAsync();
    gUiSoundService.Play(UiSound::Confirm);
    ShowToast(layoutToast);
    _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
}

void RomBrowserController::StepGridZoom(int delta)
{
    u8 oldRows = 3;
    u8 newRows = 3;
    {
        AppSettingsGuard lock(_appSettingsService);
        auto& settings = _appSettingsService->GetAppSettings();
        oldRows = std::clamp<u8>(settings.gridRows, 1, 3);
        if (delta == 0)
        {
            newRows = (oldRows > 1) ? static_cast<u8>(oldRows - 1) : 3;
        }
        else
        {
            newRows = static_cast<u8>(std::clamp(static_cast<int>(oldRows) + delta, 1, 3));
        }
        settings.gridRows = newRows;
        settings.romBrowserDisplaySettings.layout = RomBrowserLayout::HorizontalIconGrid;
    }

    SaveSettingsAsync();
    gUiSoundService.Play(newRows < oldRows ? UiSound::ZoomIn : UiSound::ZoomOut);
    ShowToast(newRows == 1 ? "Grid: 1 Row" : (newRows == 2 ? "Grid: 2 Rows" : "Grid: 3 Rows"));

    auto state = _stateMachine.GetCurrentState();
    if (state == RomBrowserState::Browser || state == RomBrowserState::DisplaySettings || state == RomBrowserState::Search)
    {
        _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
    }
}

void RomBrowserController::ToggleFavoritesView()
{
    _searchQuery[0] = 0;
    gUiSoundService.Play(UiSound::Confirm);
    if (_viewMode == RomBrowserViewMode::Favorites)
    {
        NavigateToPath(_lastFilesystemDir);
    }
    else
    {
        _pendingViewMode = RomBrowserViewMode::Favorites;
        _stateMachine.Fire(RomBrowserStateTrigger::Navigate);
    }
}

void RomBrowserController::ToggleRecentView()
{
    _searchQuery[0] = 0;
    gUiSoundService.Play(UiSound::Confirm);
    if (_viewMode == RomBrowserViewMode::Recent)
    {
        NavigateToPath(_lastFilesystemDir);
    }
    else
    {
        _pendingViewMode = RomBrowserViewMode::Recent;
        _stateMachine.Fire(RomBrowserStateTrigger::Navigate);
    }
}

void RomBrowserController::GetFullPathForFile(const FileInfo& fileInfo, char* outPath, u32 maxLen) const
{
    if (fileInfo.GetFullPath() && fileInfo.GetFullPath()[0] != 0)
    {
        StringUtil::Copy(outPath, fileInfo.GetFullPath(), maxLen);
        return;
    }
    StringUtil::Copy(outPath, _currentFolderPath, maxLen);
    u32 len = strlen(outPath);
    if (len == 0 || outPath[len - 1] != '/')
    {
        strlcat(outPath, "/", maxLen);
    }
    strlcat(outPath, fileInfo.GetFileName(), maxLen);
}

bool RomBrowserController::IsFavorite(const FileInfo& fileInfo) const
{
    if (fileInfo.GetFileType()->GetClassification() == FileTypeClassification::Folder)
        return false;

    char fullPath[256];
    GetFullPathForFile(fileInfo, fullPath, sizeof(fullPath));
    const auto& favorites = _appSettingsService->GetAppSettings().favorites;
    for (const auto& fav : favorites)
    {
        if (strcasecmp(fav.GetString(), fullPath) == 0)
            return true;
    }
    return false;
}

void RomBrowserController::RemovePathFromList(std::vector<String<char, 256>>& list, const char* fullPath)
{
    for (auto it = list.begin(); it != list.end(); ++it)
    {
        if (strcasecmp(it->GetString(), fullPath) == 0)
        {
            list.erase(it);
            break;
        }
    }
}

void RomBrowserController::ToggleFavorite(const FileInfo& fileInfo)
{
    if (_activeFavoritesBlocked)
    {
        ShowToast("Check profile in Lens");
        gUiSoundService.Play(UiSound::Cancel);
        return;
    }
    if (fileInfo.GetFileType()->GetClassification() == FileTypeClassification::Folder)
        return;

    char fullPath[256];
    GetFullPathForFile(fileInfo, fullPath, sizeof(fullPath));
    bool removed = false;
    bool added = false;
    {
        AppSettingsGuard lock(_appSettingsService);
        auto& favorites = _appSettingsService->GetAppSettings().favorites;

        for (auto it = favorites.begin(); it != favorites.end(); ++it)
        {
            if (strcasecmp(it->GetString(), fullPath) == 0)
            {
                favorites.erase(it);
                removed = true;
                break;
            }
        }

        if (!removed && favorites.size() < AppSettings::MAX_FAVORITES)
        {
            favorites.emplace_back(fullPath);
            added = true;
            RemovePathFromList(_removedProfileFavorites, fullPath);
        }
        else if (removed)
        {
            RemovePathFromList(_removedProfileFavorites, fullPath);
            _removedProfileFavorites.emplace_back(fullPath);
        }
    }

    if (!added && !removed)
    {
        gUiSoundService.Play(UiSound::Cancel);
        ShowToast("Favorites full");
        return;
    }
    gUiSoundService.Play(UiSound::FavoriteToggle);
    ShowToast(removed ? "Removed Favorite" : "Added to Favorites");
    SaveSettingsAsync();
    SaveActiveProfileFavoritesAsync();

    if (_viewMode == RomBrowserViewMode::Favorites)
    {
        if (_stateMachine.GetCurrentState() == RomBrowserState::GameInfo)
        {
            _pendingViewMode = RomBrowserViewMode::Favorites;
            _pendingPostCloseTrigger = RomBrowserStateTrigger::Navigate;
        }
        else if (_stateMachine.GetCurrentState() == RomBrowserState::Browser)
        {
            _pendingViewMode = RomBrowserViewMode::Favorites;
            _stateMachine.Fire(RomBrowserStateTrigger::Navigate);
        }
    }
}

u8 RomBrowserController::GetGameSaveSlot(const FileInfo& fileInfo) const
{
    char fullPath[256];
    GetFullPathForFile(fileInfo, fullPath, sizeof(fullPath));
    AppSettingsGuard lock(_appSettingsService);
    const auto* meta = _appSettingsService->GetAppSettings().FindGameMeta(fullPath);
    return meta ? meta->saveSlot : 0;
}

u8 RomBrowserController::CycleGameSaveSlot(const FileInfo& fileInfo)
{
    char fullPath[256];
    GetFullPathForFile(fileInfo, fullPath, sizeof(fullPath));
    u8 slot = 0;
    {
        AppSettingsGuard lock(_appSettingsService);
        auto& meta = _appSettingsService->GetAppSettings().GetOrCreateGameMeta(fullPath);
        meta.saveSlot = static_cast<u8>((meta.saveSlot + 1) & 3);
        slot = meta.saveSlot;
    }
    gUiSoundService.Play(UiSound::Confirm);
    char msg[24];
    if (slot == 0)
        mini_snprintf(msg, sizeof(msg), "Save Slot: Default");
    else
        mini_snprintf(msg, sizeof(msg), "Save Slot %u", slot);
    ShowToast(msg);
    SaveSettingsAsync();
    return slot;
}

bool RomBrowserController::BackupGameSave(const FileInfo& fileInfo, char* outStatus, u32 maxLen)
{
    if (_profileService.IsManifestCorrupt())
    {
        if (outStatus && maxLen)
            StringUtil::Copy(outStatus, "Check profile in Lens", maxLen);
        gUiSoundService.Play(UiSound::Cancel);
        return false;
    }
    char fullPath[256];
    GetFullPathForFile(fileInfo, fullPath, sizeof(fullPath));
    const u8 slot = GetGameSaveSlot(fileInfo);
    const auto& activeProfile = _profileService.GetActiveProfile();
    const bool isNdsRom = (fileInfo.GetFileType() == &NdsFileType::sInstance);
    char gameCode4[5]{};
    if (isNdsRom)
        readNdsGameCode4(fullPath, gameCode4);
    else
        aura_sanitize_gamecode4(nullptr, gameCode4);

    const bool effectiveOwner = activeProfile.isOwner || !isNdsRom;
    const bool ok = SaveSlotManager::BackupSave(
        effectiveOwner,
        activeProfile.uid8.c_str(),
        gameCode4,
        fullPath,
        fileInfo.GetFileName(),
        slot,
        outStatus,
        maxLen);
    gUiSoundService.Play(ok ? UiSound::Confirm : UiSound::Cancel);
    return ok;
}

bool RomBrowserController::GetGameCheatsEnabled(const FileInfo& fileInfo) const
{
    char fullPath[256];
    GetFullPathForFile(fileInfo, fullPath, sizeof(fullPath));
    AppSettingsGuard lock(_appSettingsService);
    const auto* meta = _appSettingsService->GetAppSettings().FindGameMeta(fullPath);
    return meta ? meta->cheatsEnabled : true;
}

bool RomBrowserController::ToggleGameCheats(const FileInfo& fileInfo)
{
    char fullPath[256];
    GetFullPathForFile(fileInfo, fullPath, sizeof(fullPath));
    bool enabled = true;
    {
        AppSettingsGuard lock(_appSettingsService);
        auto& meta = _appSettingsService->GetAppSettings().GetOrCreateGameMeta(fullPath);
        meta.cheatsEnabled = !meta.cheatsEnabled;
        enabled = meta.cheatsEnabled;
    }
    gUiSoundService.Play(UiSound::Confirm);
    ShowToast(enabled ? "Cheats: On" : "Cheats: Off");
    SaveSettingsAsync();
    return enabled;
}

bool RomBrowserController::IsGameGiftWrapped(const FileInfo& fileInfo) const
{
    if (fileInfo.GetFileType()->GetClassification() == FileTypeClassification::Folder)
        return false;

    char fullPath[256];
    GetFullPathForFile(fileInfo, fullPath, sizeof(fullPath));
    AppSettingsGuard lock(_appSettingsService);
    const auto& settings = _appSettingsService->GetAppSettings();
    const auto* meta = settings.FindGameMeta(fullPath);
    if (meta && meta->giftWrapped)
        return true;
    return settings.giftWrapMode && (!meta || (meta->playCount == 0 && !meta->unwrapped));
}

void RomBrowserController::ToggleGameGiftWrap(const FileInfo& fileInfo)
{
    if (fileInfo.GetFileType()->GetClassification() == FileTypeClassification::Folder)
        return;

    bool currentlyWrapped = IsGameGiftWrapped(fileInfo);
    char fullPath[256];
    GetFullPathForFile(fileInfo, fullPath, sizeof(fullPath));
    {
        AppSettingsGuard lock(_appSettingsService);
        auto& meta = _appSettingsService->GetAppSettings().GetOrCreateGameMeta(fullPath);
        if (currentlyWrapped)
        {
            meta.giftWrapped = false;
            meta.unwrapped = true;
        }
        else
        {
            meta.giftWrapped = true;
            meta.unwrapped = false;
        }
    }

    gUiSoundService.Play(currentlyWrapped ? UiSound::Unwrap : UiSound::FavoriteToggle);
    ShowToast(currentlyWrapped ? "Unwrapped!" : "Wrapped as Gift");
    SaveSettingsAsync();

    auto state = _stateMachine.GetCurrentState();
    if (state == RomBrowserState::Browser || state == RomBrowserState::Search ||
        state == RomBrowserState::GameInfo || state == RomBrowserState::DisplaySettings)
    {
        _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
    }
}

bool RomBrowserController::TryResolveManualPath(const FileInfo& fileInfo, char* outManualPath, u32 maxLen) const
{
    if (fileInfo.GetFileType()->GetClassification() == FileTypeClassification::Folder)
        return false;

    char fullPath[256];
    GetFullPathForFile(fileInfo, fullPath, sizeof(fullPath));

    char dirPath[256];
    const char* lastSlash = strrchr(fullPath, '/');
    if (!lastSlash || lastSlash == fullPath)
    {
        StringUtil::Copy(dirPath, "", sizeof(dirPath));
    }
    else
    {
        u32 dirLen = std::min(static_cast<u32>(lastSlash - fullPath), static_cast<u32>(sizeof(dirPath) - 1));
        memcpy(dirPath, fullPath, dirLen);
        dirPath[dirLen] = 0;
    }

    char stem[128];
    StringUtil::Copy(stem, fileInfo.GetFileName(), sizeof(stem));
    char* dot = strrchr(stem, '.');
    if (dot && dot != stem)
        *dot = 0;

    char probes[3][256];
    mini_snprintf(probes[0], sizeof(probes[0]), "%s/%s.txt", dirPath, stem);
    mini_snprintf(probes[1], sizeof(probes[1]), "%s/%s.nfo", dirPath, stem);
    mini_snprintf(probes[2], sizeof(probes[2]), "/_pico/manuals/%s.txt", stem);

    for (const auto& probe : probes)
    {
        FILINFO fi;
        if (f_stat(probe, &fi) == FR_OK && (fi.fattrib & AM_DIR) == 0 && fi.fsize > 0)
        {
            if (outManualPath && maxLen > 0)
                StringUtil::Copy(outManualPath, probe, maxLen);
            return true;
        }
    }
    return false;
}

bool RomBrowserController::HasGameManual(const FileInfo& fileInfo) const
{
    return TryResolveManualPath(fileInfo, nullptr, 0);
}

bool RomBrowserController::OpenGameManual(const FileInfo& fileInfo)
{
    char manualPath[256];
    if (!TryResolveManualPath(fileInfo, manualPath, sizeof(manualPath)))
        return false;

    char returnPath[256];
    GetFullPathForFile(fileInfo, returnPath, sizeof(returnPath));
    ViewerRequest::SetTarget(manualPath, returnPath);
    gUiSoundService.Play(UiSound::Confirm);
    gProcessManager.Goto<TextViewerProcess>();
    return true;
}

void RomBrowserController::OpenGameNotes(const FileInfo* contextFile)
{
    char title[44] = "";
    char returnPath[256];
    if (contextFile)
    {
        StringUtil::CleanRomDisplayName(title, contextFile->GetFileName(), sizeof(title));
        GetFullPathForFile(*contextFile, returnPath, sizeof(returnPath));
    }
    else
    {
        StringUtil::Copy(returnPath, _lastFilesystemDir, sizeof(returnPath));
    }
    ViewerRequest::SetTarget(title, returnPath);
    gUiSoundService.Play(UiSound::Confirm);
    gProcessManager.Goto<GameNotesProcess>();
}

void RomBrowserController::OpenActivityLog()
{
    ViewerRequest::SetTarget(_profileService.GetActiveProfile().uid8.c_str(), _lastFilesystemDir);
    gUiSoundService.Play(UiSound::Confirm);
    gProcessManager.Goto<ActivityLogProcess>();
}

void RomBrowserController::ShuffleThemeNow()
{
    u8 next = 1;
    {
        AppSettingsGuard lock(_appSettingsService);
        auto& s = _appSettingsService->GetAppSettings();
        u32 range = static_cast<u32>(SakuraColorPalette::PRESET_COUNT - 1);
        next = static_cast<u8>(1 + gRandomGenerator->NextU32(range));
        if (next == s.accentPreset && range > 1)
            next = static_cast<u8>(1 + (next % range));
        s.accentPreset = next;
    }
    SaveSettingsAsync();
    NotifyThemeSettingsChanged();
    gUiSoundService.Play(UiSound::FavoriteToggle);
    char msg[32];
    mini_snprintf(msg, sizeof(msg), "Shuffled: %s", SakuraColorPalette::PRESET_NAMES[next]);
    ShowToast(msg);
}

bool RomBrowserController::HasMultiShellSwitcher() const
{
    return LumenLaunch::ResolvePath() != nullptr;
}

bool RomBrowserController::LaunchMultiShellSwitcher()
{
    const char* switcherPath = LumenLaunch::ResolvePath();
    if (!switcherPath)
    {
        gUiSoundService.Play(UiSound::Cancel);
        ShowToast("Check Lumen on card");
        return false;
    }

    auto* loadParams = pload_getLoadParams();
    StringUtil::Copy(loadParams->romPath, switcherPath, sizeof(loadParams->romPath));
    loadParams->savePath[0] = 0;
    loadParams->arguments[0] = 0;
    loadParams->argumentsLength = 0;
    pload_setCheatData(nullptr);
    pload_setGameLanguage(-1);
    pload_setEnhancedExit(false, 0);

    char loaderErr[64]{};
    if (!pload_validateBinaries(loaderErr, sizeof(loaderErr)))
    {
        pload_releaseStagedBinaries();
        gUiSoundService.Play(UiSound::Cancel);
        ShowToast(loaderErr[0] ? loaderErr : "Missing /_pico loader files");
        return false;
    }

    if (!LumenLaunch::RequestPicker())
    {
        pload_releaseStagedBinaries();
        gUiSoundService.Play(UiSound::Cancel);
        ShowToast("Cannot open Lumen menu");
        return false;
    }

    gUiSoundService.Play(UiSound::DrawerSlide);
    ShowToast("Opening Lumen...");
    gProcessManager.Goto<PicoLoaderProcess>();
    return true;
}

void RomBrowserController::HideFile(const FileInfo& fileInfo)
{
    if (_appSettingsService->GetAppSettings().kioskMode)
    {
        gUiSoundService.Play(UiSound::Cancel);
        ShowToast("Locked: L+R+START");
        return;
    }

    char fullPath[256];
    GetFullPathForFile(fileInfo, fullPath, sizeof(fullPath));
    {
        AppSettingsGuard lock(_appSettingsService);
        auto& hidden = _appSettingsService->GetAppSettings().hiddenPaths;
        for (const auto& entry : hidden)
        {
            if (strcasecmp(entry.GetString(), fullPath) == 0)
                return;
        }
        if (hidden.size() < AppSettings::MAX_HIDDEN)
        {
            hidden.emplace_back(fullPath);
        }
    }
    gUiSoundService.Play(UiSound::Confirm);
    ShowToast("Hidden from List");
    SaveSettingsAsync();
    if (_stateMachine.GetCurrentState() == RomBrowserState::GameInfo)
    {
        _pendingPostCloseTrigger = RomBrowserStateTrigger::ChangeDisplayMode;
    }
    else
    {
        _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
    }
}

void RomBrowserController::UnhideAll()
{
    if (_appSettingsService->GetAppSettings().kioskMode)
    {
        gUiSoundService.Play(UiSound::Cancel);
        ShowToast("Locked: L+R+START");
        return;
    }

    u32 cleared = 0;
    {
        AppSettingsGuard lock(_appSettingsService);
        auto& hidden = _appSettingsService->GetAppSettings().hiddenPaths;
        cleared = static_cast<u32>(hidden.size());
        hidden.clear();
    }
    if (cleared > 0)
    {
        SaveSettingsAsync();
        gUiSoundService.Play(UiSound::Confirm);
        ShowToast("Restored Hidden Files");
        _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
    }
    else
    {
        ShowToast("No Hidden Files");
    }
}

u32 RomBrowserController::GetHiddenCount() const
{
    AppSettingsGuard lock(_appSettingsService);
    return static_cast<u32>(_appSettingsService->GetAppSettings().hiddenPaths.size());
}

bool RomBrowserController::DeleteFile(const FileInfo& fileInfo)
{
    if (_appSettingsService->GetAppSettings().kioskMode)
    {
        gUiSoundService.Play(UiSound::Cancel);
        ShowToast("Locked: L+R+START");
        return false;
    }
    if (fileInfo.IsReadOnly() ||
        fileInfo.GetFileType()->GetClassification() == FileTypeClassification::Folder)
    {
        gUiSoundService.Play(UiSound::Cancel);
        return false;
    }

    char fullPath[256];
    GetFullPathForFile(fileInfo, fullPath, sizeof(fullPath));
    if (f_unlink(fullPath) != FR_OK)
    {
        gUiSoundService.Play(UiSound::Cancel);
        return false;
    }

    {
        AppSettingsGuard lock(_appSettingsService);
        auto& settings = _appSettingsService->GetAppSettings();
        const auto count = settings.favorites.size();
        RemovePathFromList(settings.favorites, fullPath);
        if (settings.favorites.size() != count)
            _removedProfileFavorites.emplace_back(fullPath);
        RemovePathFromList(settings.recentFiles, fullPath);
        RemovePathFromList(settings.hiddenPaths, fullPath);
        auto& gm = settings.gameMeta;
        for (auto it = gm.begin(); it != gm.end();)
        {
            if (strcasecmp(it->path.GetString(), fullPath) == 0)
                it = gm.erase(it);
            else
                ++it;
        }
        if (strcasecmp(settings.lastUsedFilePath.GetString(), fullPath) == 0)
        {
            settings.lastUsedFilePath = "";
        }
    }
    SaveSettingsAsync();
    SaveActiveProfileFavoritesAsync();
    gUiSoundService.Play(UiSound::Confirm);

    if (_viewMode == RomBrowserViewMode::Favorites)
    {
        _pendingViewMode = RomBrowserViewMode::Favorites;
    }
    else if (_viewMode == RomBrowserViewMode::Recent)
    {
        _pendingViewMode = RomBrowserViewMode::Recent;
    }
    else
    {
        _pendingViewMode = RomBrowserViewMode::Filesystem;
        StringUtil::Copy(_navigatePath, _lastFilesystemDir, sizeof(_navigatePath));
    }

    if (_stateMachine.GetCurrentState() == RomBrowserState::GameInfo)
    {
        _pendingPostCloseTrigger = RomBrowserStateTrigger::Navigate;
    }
    else
    {
        _stateMachine.Fire(RomBrowserStateTrigger::Navigate);
    }
    return true;
}

void RomBrowserController::SetSearchQuery(const char* query)
{
    char next[40];
    StringUtil::Copy(next, query ? query : "", sizeof(next));
    if (strcmp(_searchQuery, next) == 0)
        return;

    StringUtil::Copy(_searchQuery, next, sizeof(_searchQuery));
    _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
}

bool RomBrowserController::TryQuickBootLastGame()
{
    const char* lastPath = _appSettingsService->GetAppSettings().lastUsedFilePath.GetString();
    if (!lastPath || lastPath[0] == 0)
        return false;

    const char* lastSlash = strrchr(lastPath, '/');
    if (!lastSlash || lastSlash[1] == 0)
        return false;

    char dirPath[256];
    if (lastSlash == lastPath)
    {
        StringUtil::Copy(dirPath, "/", sizeof(dirPath));
    }
    else
    {
        u32 dirLen = std::min((u32)(lastSlash - lastPath), (u32)(sizeof(dirPath) - 1));
        memcpy(dirPath, lastPath, dirLen);
        dirPath[dirLen] = 0;
    }
    const char* fileName = lastSlash + 1;

    Directory directory;
    if (directory.Open(dirPath) != FR_OK)
        return false;

    FILINFO fi;
    while (directory.Read(&fi) == FR_OK && fi.fname[0] != 0)
    {
        if (fi.fattrib & AM_DIR)
            continue;
        if (strcasecmp(fi.fname, fileName) == 0)
        {
            auto fileType = _fileTypeProvider.GetFileType(fi.fname);
            if (fileType == &TextFileType::sInstance ||
                fileType == &ImageFileType::sInstance ||
                fileType->GetClassification() == FileTypeClassification::Unknown)
            {
                return false;
            }
            _triggerFileInfo = FileInfo(fi.fname, fileType,
                FastFileRef(directory.GetFatFsDirectory(), &fi), fi.fattrib, lastPath);
            _stateMachine.Fire(RomBrowserStateTrigger::Launch);
            return true;
        }
    }
    return false;
}

void RomBrowserController::SetRomBrowserDisplaySettings(
    const RomBrowserDisplaySettings& romBrowserDisplaySettings)
{
    {
        AppSettingsGuard lock(_appSettingsService);
        _appSettingsService->GetAppSettings().romBrowserDisplaySettings = romBrowserDisplaySettings;
    }
    _saveSettingsPending = true;
    _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
}

void RomBrowserController::Update()
{
    if (_toastFrames > 0)
    {
        if (--_toastFrames == 0)
            _toastText[0] = 0;
    }

    if (_unwrapPendingCommit)
    {
        if (_unwrapDelayFrames > 0)
        {
            _unwrapDelayFrames--;
            if (_unwrapDelayFrames == 8 || _unwrapDelayFrames == 4)
                gUiSoundService.Play(UiSound::ScrollTick);
        }
        else
        {
            _unwrapPendingCommit = false;
            char fullPath[256];
            GetFullPathForFile(_unwrapTargetFile, fullPath, sizeof(fullPath));
            {
                AppSettingsGuard lock(_appSettingsService);
                auto& meta = _appSettingsService->GetAppSettings().GetOrCreateGameMeta(fullPath);
                meta.unwrapped = true;
                meta.giftWrapped = false;
            }
            gUiSoundService.Play(UiSound::Unwrap);
            _unwrapBurstPending = true;
            ShowToast("Unwrapped! Tap to play");
            SaveSettingsAsync();

            auto state = _stateMachine.GetCurrentState();
            if (state == RomBrowserState::Browser || state == RomBrowserState::Search ||
                state == RomBrowserState::DisplaySettings)
            {
                _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
            }
        }
    }

    _stateMachine.Update();
    if (_stateMachine.HasStateChanged())
    {
        HandleTrigger();
    }
    if (_pendingPostCloseTrigger != RomBrowserStateTrigger::None &&
        _stateMachine.GetCurrentState() == RomBrowserState::Browser)
    {
        auto trig = _pendingPostCloseTrigger;
        _pendingPostCloseTrigger = RomBrowserStateTrigger::None;
        _stateMachine.Fire(trig);
    }
    switch (_stateMachine.GetCurrentState())
    {
        case RomBrowserState::Start:
        {
            LOG_DEBUG("RomBrowserState::Start\n");
            char returnPath[256];
            if (ViewerRequest::ConsumeReturnPath(returnPath, sizeof(returnPath)))
            {
                NavigateToPath(returnPath);
                break;
            }
            const auto& lastUsed = _appSettingsService->GetAppSettings().lastUsedFilePath;
            if (strlen(lastUsed.GetString()) != 0)
            {
                NavigateToPath(lastUsed.GetString());
            }
            else
            {
                NavigateToPath("/");
            }
            break;
        }
        case RomBrowserState::LoadingFolder:
        {
            const auto& task = _navigateTask.GetTask();
            if (task.IsCompletedSuccessfully())
            {
                _navigateTask.Dispose();
                _stateMachine.Fire(RomBrowserStateTrigger::FolderLoadDone);
            }
            else if (task.IsCompleted())
            {
                _navigateTask.Dispose();
                _newSdFolder = std::make_unique<SdFolder>(nullptr, 0);
                ShowToast("Folder read failed");
                _stateMachine.Fire(RomBrowserStateTrigger::FolderLoadDone);
            }
            break;
        }
        case RomBrowserState::Launching:
        {
            if (_launchFailedPending)
            {
                _launchFailedPending = false;
                if (_toastFrames == 0 || _toastText[0] == '\0')
                    ShowToast("Launch failed");
                _stateMachine.Fire(RomBrowserStateTrigger::Navigate);
            }
            break;
        }
        default:
        {
            break;
        }
    }
}

void RomBrowserController::HandleTrigger()
{
    switch (_stateMachine.GetLastTrigger())
    {
        case RomBrowserStateTrigger::Navigate:
            HandleNavigateTrigger();
            break;

        case RomBrowserStateTrigger::FolderLoadDone:
            HandleFolderLoadDoneTrigger();
            break;

        case RomBrowserStateTrigger::Launch:
            HandleLaunchTrigger();
            break;

        case RomBrowserStateTrigger::ChangeDisplayMode:
            HandleChangeDisplayModeTrigger();
            break;

        case RomBrowserStateTrigger::GotoSettingsScreen:
            HandleGotoSettingsScreenTrigger();
            break;

        default:
            break;
    }
}

void RomBrowserController::HandleNavigateTrigger()
{
    LOG_DEBUG("RomBrowserStateTrigger::Navigate\n");
    _navigateTask = _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
    {
        if (!_coverRepository)
        {
            _coverRepository = std::make_unique<CoverRepository>();
            _coverRepository->Initialize();
        }
        if (!_iconRepository)
        {
            _iconRepository = std::make_unique<IconRepository>();
            _iconRepository->Initialize();
        }
        if (!_bannerRepository)
        {
            _bannerRepository = std::make_unique<BannerRepository>();
            _bannerRepository->Initialize();
        }
        if (!_cheatRepository)
        {
            _cheatRepository = UsrCheatRepositoryFactory().FromUsrCheatDat("/_pico/usrcheat.dat");
            if (!_cheatRepository)
            {
                _cheatRepository = std::make_unique<EmptyCheatRepository>();
            }
        }

        u64 startTick = gTickCounter.GetValue();
        _navigateFileName = nullptr;
        SdFolderFactory sdFolderFactory { &_fileTypeProvider };
        if (_pendingViewMode == RomBrowserViewMode::Favorites)
        {
            StringUtil::Copy(_currentFolderPath, "Favorites", sizeof(_currentFolderPath));
            AppSettingsGuard lock(_appSettingsService);
            _newSdFolder = sdFolderFactory.CreateFromPathList(_appSettingsService->GetAppSettings().favorites);
        }
        else if (_pendingViewMode == RomBrowserViewMode::Recent)
        {
            StringUtil::Copy(_currentFolderPath, "Recent", sizeof(_currentFolderPath));
            AppSettingsGuard lock(_appSettingsService);
            _newSdFolder = sdFolderFactory.CreateFromPathList(_appSettingsService->GetAppSettings().recentFiles);
        }
        else
        {
            if (strcmp(_navigatePath, "/") != 0) // can't f_stat on root dir
            {
                FILINFO fileInfo;
                if (f_stat(_navigatePath, &fileInfo) != FR_OK)
                {
                    StringUtil::Copy(_navigatePath, "/", sizeof(_navigatePath) / sizeof(_navigatePath[0]));
                }
                else if (!(fileInfo.fattrib & AM_DIR))
                {
                    char* slash = strrchr(_navigatePath, '/');
                    if (slash)
                    {
                        _navigateFileName = slash + 1;
                        if (slash == _navigatePath)
                        {
                            // Preserve root "/" while keeping _navigateFileName intact via separate buffer
                            static TCHAR sRootFileBuf[256];
                            StringUtil::Copy(sRootFileBuf, _navigateFileName, sizeof(sRootFileBuf));
                            _navigateFileName = sRootFileBuf;
                            StringUtil::Copy(_navigatePath, "/", sizeof(_navigatePath));
                        }
                        else
                        {
                            *slash = 0;
                        }
                    }
                    else
                    {
                        static TCHAR sRelFileBuf[256];
                        StringUtil::Copy(sRelFileBuf, _navigatePath, sizeof(sRelFileBuf));
                        _navigateFileName = sRelFileBuf;
                        StringUtil::Copy(_navigatePath, "/", sizeof(_navigatePath));
                    }
                }
            }
            if (f_chdir(_navigatePath) != FR_OK)
                f_chdir("/");
            f_getcwd(_currentFolderPath, sizeof(_currentFolderPath));
            if (_currentFolderPath[0] == 0)
                StringUtil::Copy(_currentFolderPath, "/", sizeof(_currentFolderPath));
            StringUtil::Copy(_lastFilesystemDir, _currentFolderPath, sizeof(_lastFilesystemDir));
            _newSdFolder = sdFolderFactory.CreateFromPath(".");
            if (!_newSdFolder)
                _newSdFolder = std::make_unique<SdFolder>(nullptr, 0);
        }
        u64 endTick = gTickCounter.GetValue();
        LOG_DEBUG("Loading files in folder took: %d us\n", (u32)TickCounter::TicksToMicroSeconds(endTick - startTick));
        return TaskResult<void>::Completed();
    });
}

void RomBrowserController::HandleFolderLoadDoneTrigger()
{
    LOG_DEBUG("RomBrowserStateTrigger::FolderLoadDone\n");
    _viewMode = _pendingViewMode;
    _romBrowserViewModel.Reset();
    _sdFolder = std::move(_newSdFolder);
    _romBrowserViewModel = SharedPtr<RomBrowserViewModel>::MakeShared(this, _navigateFileName);
}

void RomBrowserController::HandleLaunchTrigger()
{
    LOG_DEBUG("RomBrowserStateTrigger::Launch\n");
    if (_triggerFileInfo.GetFileType() == &TextFileType::sInstance)
    {
        char fullPath[256];
        GetFullPathForFile(_triggerFileInfo, fullPath, sizeof(fullPath));
        ViewerRequest::SetTarget(fullPath, fullPath);
        gProcessManager.Goto<TextViewerProcess>();
        return;
    }
    if (_triggerFileInfo.GetFileType() == &ImageFileType::sInstance)
    {
        char fullPath[256];
        GetFullPathForFile(_triggerFileInfo, fullPath, sizeof(fullPath));
        ViewerRequest::SetTarget(fullPath, fullPath);
        gProcessManager.Goto<ImageViewerProcess>();
        return;
    }
    _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
    {
        if (!_cheatRepository)
        {
            _cheatRepository = UsrCheatRepositoryFactory().FromUsrCheatDat("/_pico/usrcheat.dat");
            if (!_cheatRepository)
            {
                _cheatRepository = std::make_unique<EmptyCheatRepository>();
            }
        }
        GetFullPathForFile(_triggerFileInfo, _navigatePath, sizeof(_navigatePath));
        LoadCheats();
        SetPicoLoaderParams();
        return TaskResult<void>::Completed();
    });
}

void RomBrowserController::HandleChangeDisplayModeTrigger()
{
    LOG_DEBUG("RomBrowserStateTrigger::ChangeDisplayMode\n");
    _romBrowserViewModel = SharedPtr<RomBrowserViewModel>::MakeShared(this);
}

void RomBrowserController::HandleGotoSettingsScreenTrigger()
{
    gProcessManager.Goto<SettingsProcess>();
}

void RomBrowserController::RecordRecentFile(const char* fullPath)
{
    if (!fullPath || fullPath[0] == 0)
        return;

    auto& recent = _appSettingsService->GetAppSettings().recentFiles;
    RemovePathFromList(recent, fullPath);
    recent.insert(recent.begin(), String<char, 256>(fullPath));
    if (recent.size() > AppSettings::MAX_RECENT)
    {
        recent.resize(AppSettings::MAX_RECENT);
    }
}

void RomBrowserController::UpdateLastUsedFilepath(const char* gameCode)
{
    rtc_datetime_t dt { };
    rtc_readDateTime(&dt);
    u16 today = AppSettings::PackDate(static_cast<u16>(2000 + dt.date.year), dt.date.month, dt.date.monthDay);
    {
        AppSettingsGuard lock(_appSettingsService);
        auto& settings = _appSettingsService->GetAppSettings();
        settings.lastUsedFilePath = _navigatePath;
        RecordRecentFile(_navigatePath);
        auto& meta = settings.GetOrCreateGameMeta(_navigatePath);
        meta.unwrapped = true;
        meta.giftWrapped = false;
    }
    if (!RecordProfileLaunch(_profileService.GetActiveProfile().uid8.c_str(), gameCode, _navigatePath, today))
        LOG_WARNING("Could not save player activity\n");
    _appSettingsService->Save();
}

void RomBrowserController::SetPicoLoaderParams()
{
    if (_profileService.IsManifestCorrupt())
    {
        // The fallback owner exists for rendering only and cannot select a save.
        gUiSoundService.Play(UiSound::Cancel);
        ShowToast("Check profile in Lens");
        _launchFailedPending = true;
        return;
    }
    auto loadParams = pload_getLoadParams();
    loadParams->savePath[0] = 0;
    loadParams->arguments[0] = 0;
    loadParams->argumentsLength = 0;

    const auto& activeProfile = _profileService.GetActiveProfile();
    const bool isOwner = activeProfile.isOwner;
    const char* activeUid = activeProfile.uid8.c_str();
    const u16 quickReturnMask = (activeProfile.exitComboKeys != 0)
        ? activeProfile.exitComboKeys
        : AURA_DEFAULT_QUICK_RETURN;

    const bool isNdsRom = (_triggerFileInfo.GetFileType() == &NdsFileType::sInstance);
    char gameCode4[5]{};
    u8 saveSlot = 0;
    char slotSavePath[AURA_MAX_SAVE_PATH]{};
    if (isNdsRom)
    {
        readNdsGameCode4(_navigatePath, gameCode4);
        {
            AppSettingsGuard lock(_appSettingsService);
            const auto* meta = _appSettingsService->GetAppSettings().FindGameMeta(_navigatePath);
            if (meta && meta->saveSlot > 0 && meta->saveSlot <= 3)
            {
                saveSlot = meta->saveSlot;
                SaveSlotManager::BuildSavePathForRom(
                    isOwner, activeUid, gameCode4, _navigatePath, saveSlot,
                    slotSavePath, sizeof(slotSavePath));
            }
        }

        char hotkeyErr[64]{};
        if (!aura_validate_hotkey_set(quickReturnMask, 0, 0, hotkeyErr, sizeof(hotkeyErr)))
        {
            gUiSoundService.Play(UiSound::Cancel);
            ShowToast(hotkeyErr[0] ? hotkeyErr : "Invalid hotkey");
            _launchFailedPending = true;
            return;
        }
        pload_setGameLanguage(activeProfile.languageOverride);
        pload_setEnhancedExit(true, quickReturnMask);
    }
    else
    {
        pload_setGameLanguage(-1);
        pload_setEnhancedExit(false, 0);
    }

    if (_triggerFileInfo.GetFileType()->TrySetLaunchParameters(loadParams, _navigatePath))
    {
        char loaderErr[64]{};
        if (!pload_validateBinaries(loaderErr, sizeof(loaderErr)))
        {
            pload_releaseStagedBinaries();
            gUiSoundService.Play(UiSound::Cancel);
            ShowToast(loaderErr[0] ? loaderErr : "Missing /_pico loader files");
            _launchFailedPending = true;
            return;
        }
        if (isNdsRom)
        {
            LegacySaveConflict legacyConflict{};
            if (SaveSlotManager::DiscoverLegacyCrc8Save(
                    isOwner, activeUid, gameCode4, _navigatePath, saveSlot, legacyConflict))
            {
                pload_releaseStagedBinaries();
                gUiSoundService.Play(UiSound::Cancel);
                const char* reason = legacyConflict.ioError
                    ? "Save check I/O error"
                    : (legacyConflict.fnvCollision
                        ? "Save ID collision - blocked"
                        : "Legacy save found - migrate first");
                ShowToast(reason);
                _launchFailedPending = true;
                return;
            }
            if (!isOwner)
            {
                char checkSavePath[AURA_MAX_SAVE_PATH]{};
                if (!SaveSlotManager::BuildSavePathForRom(
                        false, activeUid, gameCode4, _navigatePath, saveSlot,
                        checkSavePath, sizeof(checkSavePath)))
                {
                    pload_releaseStagedBinaries();
                    gUiSoundService.Play(UiSound::Cancel);
                    ShowToast("Save path too long");
                    _launchFailedPending = true;
                    return;
                }
                const AuraSaveBindResult bindRes = SaveSlotManager::CheckOrBindSaveRom(checkSavePath, _navigatePath, true);
                if (bindRes == AURA_BIND_COLLISION || bindRes == AURA_BIND_ERROR)
                {
                    pload_releaseStagedBinaries();
                    gUiSoundService.Play(UiSound::Cancel);
                    ShowToast(
                        bindRes == AURA_BIND_COLLISION ? "Save ID collision - blocked" : "Save metadata error");
                    _launchFailedPending = true;
                    return;
                }
            }
            char launchErr[64]{};
            if (!PreparePicoLoaderNdsLaunch(
                    activeUid,
                    isOwner,
                    _navigatePath,
                    gameCode4,
                    isOwner ? slotSavePath : nullptr,
                    quickReturnMask,
                    0,
                    0,
                    loadParams->savePath,
                    sizeof(loadParams->savePath),
                    launchErr,
                    sizeof(launchErr),
                    saveSlot))
            {
                pload_releaseStagedBinaries();
                gUiSoundService.Play(UiSound::Cancel);
                ShowToast(launchErr[0] ? launchErr : "Launch prep failed");
                _launchFailedPending = true;
                return;
            }
        }
        // Count only a validated handoff. A failed preflight must not alter history.
        UpdateLastUsedFilepath(gameCode4);
        gProcessManager.Goto<PicoLoaderProcess>();
    }
    else
    {
        LOG_FATAL("Failed to set launch parameters.\n");
        _launchFailedPending = true;
    }
}

void RomBrowserController::LoadCheats() const
{
    bool cheatsDisabled = false;
    {
        AppSettingsGuard lock(_appSettingsService);
        const auto* meta = _appSettingsService->GetAppSettings().FindGameMeta(_navigatePath);
        cheatsDisabled = (meta && !meta->cheatsEnabled);
    }
    if (cheatsDisabled)
    {
        pload_setCheatData(nullptr);
        return;
    }
    auto cheats = _cheatRepository->GetCheatsForGame(_triggerFileInfo.GetFastFileRef());
    auto cheatData = PicoLoaderCheatDataFactory().CreateCheatData(cheats);
    pload_setCheatData(cheatData);
}
