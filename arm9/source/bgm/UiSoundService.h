#pragma once
#include <nds/ndstypes.h>

enum class UiSound : u8
{
    ScrollTick = 0,
    DrawerSlide,
    FavoriteToggle,
    Confirm,
    Cancel,
    ZoomIn,
    ZoomOut,
    Unwrap,
    Count
};

/// @brief Synthesizes and plays lightweight tactile M3 Sakura-inspired UI chimes
/// using DS sound channels 4..7 so background music (channels 0..1) is unaffected.
class UiSoundService
{
public:
    void Initialize();
    void SetEnabled(bool enabled) { _enabled = enabled; }
    bool IsEnabled() const { return _enabled; }

    void Play(UiSound sound);

private:
    bool _initialized = false;
    bool _enabled = true;
    u8 _nextChannelSlot = 0;
    u64 _lastTickSoundTime = 0;
};

extern UiSoundService gUiSoundService;
