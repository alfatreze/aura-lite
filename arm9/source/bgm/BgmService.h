#pragma once
#include <memory>
#include <vector>
#include <libtwl/rtos/rtosMutex.h>
#include "core/String.h"
#include "IAudioStreamPlayer.h"
#include "services/settings/IAppSettingsService.h"
#include "rng/RandomGenerator.h"
#include "IBgmService.h"

/// @brief Thread-safe background music service with cached theme tracklist navigation.
class BgmService : public IBgmService
{
public:
    BgmService(
        std::unique_ptr<IAudioStreamPlayer> audioStreamPlayer,
        IAppSettingsService& appSettingsService,
        RandomGenerator& randomGenerator);

    bool StartBgm(const TCHAR* filePath) override;
    void StartBgmFromConfig() override;
    void StopBgm() override;
    bool IsPlaying() const override;
    void TogglePlayback() override;
    void NextTrack() override;

private:
    std::unique_ptr<IAudioStreamPlayer> _audioStreamPlayer;
    IAppSettingsService& _appSettingsService;
    RandomGenerator& _randomGenerator;
    mutable rtos_mutex_t _mutex;
    std::vector<String<TCHAR, 128>> _tracks;
    u32 _currentTrackIndex = 0;
    bool _isPlaying = false;

    void RefreshTrackListUnlocked();
    bool StartBgmUnlocked(const TCHAR* filePath);
    void StopBgmUnlocked();
};
