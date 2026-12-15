#include "common.h"
#include <array>
#include <string.h>
#include "fat/Directory.h"
#include "picoLoaderBootstrap.h"
#include "PicoLoaderProcess.h"
#include "settings/SettingsProcess.h"
#include "FileType/ExtensionFileTypeProvider.h"
#include "FileType/FileType.h"
#include "SdFolderFactory.h"
#include "services/settings/IAppSettingsService.h"
#include "cheats/UsrCheatRepositoryFactory.h"
#include "cheats/EmptyCheatRepository.h"
#include "cheats/PicoLoaderCheatDataFactory.h"
#include "RomBrowserController.h"

RomBrowserController::RomBrowserController(
    IAppSettingsService* appSettingsService, TaskQueueBase* ioTaskQueue,
    TaskQueueBase* bgTaskQueue)
    : _appSettingsService(appSettingsService)
    , _ioTaskQueue(ioTaskQueue), _bgTaskQueue(bgTaskQueue)
    , _fileTypeProvider(appSettingsService->GetAppSettings()) { }

void RomBrowserController::NavigateUp()
{
    if (_viewMode != RomBrowserViewMode::Filesystem)
    {
        NavigateToPath(_lastFilesystemDir);
        return;
    }
    NavigateToPath("..");
}

void RomBrowserController::NavigateToPath(const TCHAR* name)
{
    _pendingViewMode = RomBrowserViewMode::Filesystem;
    StringUtil::Copy(_navigatePath, name, sizeof(_navigatePath) / sizeof(_navigatePath[0]));
    _stateMachine.Fire(RomBrowserStateTrigger::Navigate);
}

void RomBrowserController::LaunchFile(const FileInfo& fileInfo)
{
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
    _stateMachine.Fire(RomBrowserStateTrigger::ShowDisplaySettings);
}

void RomBrowserController::HideDisplaySettings()
{
    if (_saveSettingsPending)
    {
        _saveSettingsPending = false;
        _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
        {
            _appSettingsService->Save();
            return TaskResult<void>::Completed();
        });
    }
    _stateMachine.Fire(RomBrowserStateTrigger::HideDisplaySettings);
}

void RomBrowserController::GotoSettingsScreen()
{
    _stateMachine.Fire(RomBrowserStateTrigger::GotoSettingsScreen);
}

void RomBrowserController::CycleLayout()
{
    auto settings = GetRomBrowserDisplaySettings();
    switch (settings.layout)
    {
        case RomBrowserLayout::BannerList:
            settings.layout = RomBrowserLayout::VerticalIconGrid;
            break;
        case RomBrowserLayout::VerticalIconGrid:
            settings.layout = RomBrowserLayout::HorizontalIconGrid;
            break;
        case RomBrowserLayout::HorizontalIconGrid:
            settings.layout = RomBrowserLayout::CoverFlow;
            break;
        case RomBrowserLayout::CoverFlow:
        default:
            settings.layout = RomBrowserLayout::BannerList;
            break;
    }
    _appSettingsService->GetAppSettings().romBrowserDisplaySettings = settings;
    _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
    {
        _appSettingsService->Save();
        return TaskResult<void>::Completed();
    });
    _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
}

void RomBrowserController::ToggleFavoritesView()
{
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

void RomBrowserController::ToggleFavorite(const FileInfo& fileInfo)
{
    if (fileInfo.GetFileType()->GetClassification() == FileTypeClassification::Folder)
        return;

    char fullPath[256];
    GetFullPathForFile(fileInfo, fullPath, sizeof(fullPath));
    auto& favorites = _appSettingsService->GetAppSettings().favorites;

    bool removed = false;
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
    }

    _ioTaskQueue->Enqueue([this] (const vu8& cancelRequested)
    {
        _appSettingsService->Save();
        return TaskResult<void>::Completed();
    });

    if (_viewMode == RomBrowserViewMode::Favorites && _stateMachine.GetCurrentState() == RomBrowserState::Browser)
    {
        _pendingViewMode = RomBrowserViewMode::Favorites;
        _stateMachine.Fire(RomBrowserStateTrigger::Navigate);
    }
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
    _appSettingsService->GetAppSettings().romBrowserDisplaySettings = romBrowserDisplaySettings;
    _saveSettingsPending = true;
    _stateMachine.Fire(RomBrowserStateTrigger::ChangeDisplayMode);
}

void RomBrowserController::Update()
{
    _stateMachine.Update();
    if (_stateMachine.HasStateChanged())
    {
        HandleTrigger();
    }
    switch (_stateMachine.GetCurrentState())
    {
        case RomBrowserState::Start:
        {
            LOG_DEBUG("RomBrowserState::Start\n");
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
            if (_navigateTask.GetTask().IsCompletedSuccessfully())
            {
                _navigateTask.Dispose();
                _stateMachine.Fire(RomBrowserStateTrigger::FolderLoadDone);
            }
            break;
        }
        case RomBrowserState::Launching:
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
                // When usrcheat.dat is not found or cannot be read use a dummy empty cheat repository
                _cheatRepository = std::make_unique<EmptyCheatRepository>();
            }
        }

        u64 startTick = gTickCounter.GetValue();
        _navigateFileName = nullptr;
        SdFolderFactory sdFolderFactory { &_fileTypeProvider };
        if (_pendingViewMode == RomBrowserViewMode::Favorites)
        {
            StringUtil::Copy(_currentFolderPath, "Favorites", sizeof(_currentFolderPath));
            _newSdFolder = sdFolderFactory.CreateFromPathList(_appSettingsService->GetAppSettings().favorites);
        }
        else if (_pendingViewMode == RomBrowserViewMode::Recent)
        {
            StringUtil::Copy(_currentFolderPath, "Recent", sizeof(_currentFolderPath));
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
                    _navigateFileName = strrchr(_navigatePath, '/') + 1;
                    _navigateFileName[-1] = 0;
                }
            }
            f_chdir(_navigatePath);
            f_getcwd(_currentFolderPath, sizeof(_currentFolderPath));
            if (_currentFolderPath[0] == 0)
                StringUtil::Copy(_currentFolderPath, "/", sizeof(_currentFolderPath));
            StringUtil::Copy(_lastFilesystemDir, _currentFolderPath, sizeof(_lastFilesystemDir));
            _newSdFolder = sdFolderFactory.CreateFromPath(".");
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
        UpdateLastUsedFilepath();
        SetPicoLoaderParams();
        LoadCheats();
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
    for (auto it = recent.begin(); it != recent.end(); ++it)
    {
        if (strcasecmp(it->GetString(), fullPath) == 0)
        {
            recent.erase(it);
            break;
        }
    }
    recent.insert(recent.begin(), String<char, 256>(fullPath));
    if (recent.size() > AppSettings::MAX_RECENT)
    {
        recent.resize(AppSettings::MAX_RECENT);
    }
}

void RomBrowserController::UpdateLastUsedFilepath()
{
    GetFullPathForFile(_triggerFileInfo, _navigatePath, sizeof(_navigatePath));
    _appSettingsService->GetAppSettings().lastUsedFilePath = _navigatePath;
    RecordRecentFile(_navigatePath);
    _appSettingsService->Save();
}

void RomBrowserController::SetPicoLoaderParams() const
{
    auto loadParams = pload_getLoadParams();
    loadParams->savePath[0] = 0;
    loadParams->arguments[0] = 0;
    loadParams->argumentsLength = 0;
    if (_triggerFileInfo.GetFileType()->TrySetLaunchParameters(loadParams, _navigatePath))
    {
        gProcessManager.Goto<PicoLoaderProcess>();
    }
    else
    {
        LOG_FATAL("Failed to set launch parameters.\n");
    }
}

void RomBrowserController::LoadCheats() const
{
    auto cheats = _cheatRepository->GetCheatsForGame(_triggerFileInfo.GetFastFileRef());
    auto cheatData = PicoLoaderCheatDataFactory().CreateCheatData(cheats);
    pload_setCheatData(cheatData);
}
