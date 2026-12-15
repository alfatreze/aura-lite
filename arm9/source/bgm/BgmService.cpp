#include "common.h"
#include "core/mini-printf.h"
#include "Pcm16FileAudioStream.h"
#include "BcstmAudioStream.h"
#include "romBrowser/SdFolder.h"
#include "romBrowser/SdFolderFactory.h"
#include "romBrowser/FileType/NullFileTypeProvider.h"
#include "BgmService.h"

void BgmService::RefreshTrackList()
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

bool BgmService::StartBgm(const TCHAR* filePath)
{
    auto stream = std::make_unique<BcstmAudioStream>();
    if (!stream->Open(filePath))
        return false;

    _isPlaying = _audioStreamPlayer->StartPlayback(std::move(stream));
    return _isPlaying;
}

void BgmService::StartBgmFromConfig()
{
    if (!_appSettingsService.GetAppSettings().bgmEnabled)
    {
        StopBgm();
        return;
    }
    RefreshTrackList();
    if (_tracks.empty())
    {
        StopBgm();
        return;
    }
    _currentTrackIndex = _randomGenerator.NextU32(_tracks.size());
    if (!StartBgm(_tracks[_currentTrackIndex].GetString()))
    {
        StopBgm();
    }
}

void BgmService::StopBgm()
{
    _audioStreamPlayer->StopPlayback();
    _isPlaying = false;
}

void BgmService::TogglePlayback()
{
    if (_isPlaying)
    {
        StopBgm();
        return;
    }
    if (_tracks.empty())
    {
        StartBgmFromConfig();
        return;
    }
    StartBgm(_tracks[_currentTrackIndex % _tracks.size()].GetString());
}

void BgmService::NextTrack()
{
    if (_tracks.empty())
    {
        RefreshTrackList();
    }
    if (_tracks.empty())
    {
        StopBgm();
        return;
    }
    _currentTrackIndex = (_currentTrackIndex + 1) % _tracks.size();
    StartBgm(_tracks[_currentTrackIndex].GetString());
}
