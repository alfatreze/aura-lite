#pragma once
#include <memory>
#include <vector>
#include "core/String.h"
#include "IAudioStreamPlayer.h"
#include "services/settings/IAppSettingsService.h"
#include "rng/RandomGenerator.h"
#include "IBgmService.h"

/// @brief Class implementing a background music service.
class BgmService : public IBgmService
{
public:
    BgmService(
        std::unique_ptr<IAudioStreamPlayer> audioStreamPlayer,
        IAppSettingsService& appSettingsService,
        RandomGenerator& randomGenerator)
        : _audioStreamPlayer(std::move(audioStreamPlayer))
        , _appSettingsService(appSettingsService)
        , _randomGenerator(randomGenerator) { }

    bool StartBgm(const TCHAR* filePath) override;
    void StartBgmFromConfig() override;
    void StopBgm() override;
    bool IsPlaying() const override { return _isPlaying; }
    void TogglePlayback() override;
    void NextTrack() override;

private:
    std::unique_ptr<IAudioStreamPlayer> _audioStreamPlayer;
    IAppSettingsService& _appSettingsService;
    RandomGenerator& _randomGenerator;
    std::vector<String<TCHAR, 128>> _tracks;
    u32 _currentTrackIndex = 0;
    bool _isPlaying = false;

    void RefreshTrackList();
};
