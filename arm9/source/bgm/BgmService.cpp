#include "common.h"
#include "core/mini-printf.h"
#include "Pcm16FileAudioStream.h"
#include "BcstmAudioStream.h"
#include "romBrowser/SdFolder.h"
#include "romBrowser/SdFolderFactory.h"
#include "romBrowser/FileType/NullFileTypeProvider.h"
#include "BgmService.h"

BgmService::BgmService(
    std::unique_ptr<IAudioStreamPlayer> audioStreamPlayer,
    IAppSettingsService& appSettingsService,
    RandomGenerator& randomGenerator)
    : _audioStreamPlayer(std::move(audioStreamPlayer))
    , _appSettingsService(appSettingsService)
    , _randomGenerator(randomGenerator)
{
    rtos_createMutex(&_mutex);
}

void BgmService::RefreshTrackListUnlocked()
{
    _tracks.clear();
    TCHAR dirBuffer[128];
    mini_snprintf(dirBuffer, sizeof(dirBuffer), "/_pico/themes/%s/bgm", _appSettingsService.GetAppSettings().theme.GetString());
    NullFileTypeProvider fileTypeProvider;
    auto bgmFolder = SdFolderFactory(&fileTypeProvider).CreateFromPath(dirBuffer);
    if (!bgmFolder)
        return;

    for (int i = 0; i < bgmFolder->GetFileCount(); ++i)
    {
        const auto* file = bgmFolder->GetFiles()[i];
        if (file->GetFileType()->GetClassification() == FileTypeClassification::Folder || file->GetFileName()[0] == '.')
            continue;

        TCHAR fullPath[128];
        mini_snprintf(fullPath, sizeof(fullPath), "%s/%s", dirBuffer, file->GetFileName());
        _tracks.emplace_back(fullPath);
    }
}

bool BgmService::StartBgmUnlocked(const TCHAR* filePath)
{
    auto stream = std::make_unique<BcstmAudioStream>();
    if (!stream->Open(filePath))
        return false;

    _isPlaying = _audioStreamPlayer->StartPlayback(std::move(stream));
    return _isPlaying;
}

void BgmService::StopBgmUnlocked()
{
    _audioStreamPlayer->StopPlayback();
    _isPlaying = false;
}

bool BgmService::StartBgm(const TCHAR* filePath)
{
    rtos_lockMutex(&_mutex);
    bool result = StartBgmUnlocked(filePath);
    rtos_unlockMutex(&_mutex);
    return result;
}

void BgmService::StartBgmFromConfig()
{
    rtos_lockMutex(&_mutex);
    if (!_appSettingsService.GetAppSettings().bgmEnabled)
    {
        StopBgmUnlocked();
        rtos_unlockMutex(&_mutex);
        return;
    }
    RefreshTrackListUnlocked();
    if (_tracks.empty())
    {
        StopBgmUnlocked();
        rtos_unlockMutex(&_mutex);
        return;
    }
    _currentTrackIndex = _randomGenerator.NextU32(_tracks.size());
    if (!StartBgmUnlocked(_tracks[_currentTrackIndex].GetString()))
    {
        StopBgmUnlocked();
    }
    rtos_unlockMutex(&_mutex);
}

void BgmService::StopBgm()
{
    rtos_lockMutex(&_mutex);
    StopBgmUnlocked();
    rtos_unlockMutex(&_mutex);
}

bool BgmService::IsPlaying() const
{
    rtos_lockMutex(&_mutex);
    bool playing = _isPlaying;
    rtos_unlockMutex(&_mutex);
    return playing;
}

void BgmService::TogglePlayback()
{
    rtos_lockMutex(&_mutex);
    if (_isPlaying)
    {
        StopBgmUnlocked();
        rtos_unlockMutex(&_mutex);
        return;
    }
    if (_tracks.empty())
    {
        RefreshTrackListUnlocked();
    }
    if (!_tracks.empty())
    {
        StartBgmUnlocked(_tracks[_currentTrackIndex % _tracks.size()].GetString());
    }
    rtos_unlockMutex(&_mutex);
}

void BgmService::NextTrack()
{
    rtos_lockMutex(&_mutex);
    if (_tracks.empty())
    {
        RefreshTrackListUnlocked();
    }
    if (_tracks.empty())
    {
        StopBgmUnlocked();
        rtos_unlockMutex(&_mutex);
        return;
    }
    _currentTrackIndex = (_currentTrackIndex + 1) % _tracks.size();
    StartBgmUnlocked(_tracks[_currentTrackIndex].GetString());
    rtos_unlockMutex(&_mutex);
}
