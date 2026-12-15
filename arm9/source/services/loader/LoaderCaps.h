#pragma once

#include <nds/ndstypes.h>

enum class LoaderBackend : u8
{
    PicoLoader = 0,
    NdsBootstrap3dsSd = 1,
};

struct LoaderCapabilities
{
    LoaderBackend backend;
    bool supportsQuickReturn;
    bool supportsCheats;
    bool supportsRasalopaPlaytime;
    bool supportsWidescreen;
    const char* displayName;
};

LoaderCapabilities DetectLoaderCaps(bool isDsiSdMode, bool hasPicoLoaderBins, bool hasNdsBootstrapNds);

/// @brief Atomically backs up /_nds/nds-bootstrap.ini -> /_aura/backups/nds-bootstrap.ini.bak before staging launch INI.
bool PrepareNdsBootstrapLaunchSafe(const char* romPath, const char* savePath, bool widescreen);

/// @brief Accumulates playtime minutes for gameCode in crash-safe /_aura/playtime.txt (rasalopa-compatible).
bool RecordRasalopaPlaytimeSession(const char* gameCode, u32 durationMinutes);

/// @brief Reads accumulated playtime minutes for gameCode from /_aura/playtime.txt.
u32 LoadRasalopaPlaytimeTotal(const char* gameCode);
