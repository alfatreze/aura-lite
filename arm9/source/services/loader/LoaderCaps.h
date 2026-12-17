#pragma once

#include <nds/ndstypes.h>
#include <stddef.h>
#include "aura/aura_launch_state.h"

enum class LoaderBackend : u8
{
    PicoLoader = 0,
    NdsBootstrap3dsSd = 1,
};

enum class NdsBootstrapRestoreStatus : u8
{
    Clean = 0,
    RestoredOriginal,
    RemovedStagedOriginalAbsent,
    SkippedExternalModification,
    FailedPreserveEvidence,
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

/// @brief Atomically backs up /_nds/nds-bootstrap.ini -> /_aura/backups/nds-bootstrap.ini.bak and records
///        /_aura/state/nds-bootstrap.tx.json before staging launch INI with SAV_PATH.
bool PrepareNdsBootstrapLaunchSafe(const char* romPath, const char* savePath, bool widescreen);

/// @brief Safely restores or cleans up /_nds/nds-bootstrap.ini using /_aura/state/nds-bootstrap.tx.json.
NdsBootstrapRestoreStatus RestoreNdsBootstrapIniTx();

/// @brief Accumulates playtime minutes for gameCode in crash-safe /_aura/p/owner001/playtime.json (migrating legacy .txt).
bool RecordRasalopaPlaytimeSession(const char* gameCode, u32 durationMinutes);

/// @brief Reads accumulated playtime minutes for gameCode from /_aura/p/owner001/playtime.json (migrating legacy .txt).
u32 LoadRasalopaPlaytimeTotal(const char* gameCode);

/// @brief Accumulates playtime minutes for uid8 + gameCode in canonical /_aura/p/<uid8>/playtime.json (with optional idempotent sessionId).
bool RecordRasalopaPlaytimeSessionForProfile(
    const char* uid8,
    const char* gameCode,
    u32 durationMinutes,
    const char* sessionId = nullptr);

/// @brief Reads accumulated playtime minutes for uid8 + gameCode from canonical /_aura/p/<uid8>/playtime.json (migrating legacy .txt).
u32 LoadRasalopaPlaytimeTotalForProfile(const char* uid8, const char* gameCode);

/// @brief Atomically persists /_aura/state/launch.json.
bool SaveAuraLaunchStateAtomic(const AuraLaunchState& state);

/// @brief Reads and validates /_aura/state/launch.json with full Missing/IoError/Corrupt/Ok status.
AuraLaunchPeekStatus LoadAuraLaunchStatePeekStatus(AuraLaunchState& outState);

/// @brief Reads and validates /_aura/state/launch.json without unlinking it.
bool LoadAuraLaunchStatePeek(AuraLaunchState& outState);

/// @brief Unlinks /_aura/state/launch.json and its .part/.bak sidecars after durable handling.
bool AckAuraLaunchState();

/// @brief Loads and consumes (deletes) /_aura/state/launch.json.
bool LoadAndConsumeAuraLaunchState(AuraLaunchState& outState);

/// @brief Consumes /_aura/state/launch.json and credits playtime (whole minutes from returned frames / 3600) to the launching profile + gameCode.
bool ConsumeLaunchStateAndCreditPlaytime(u32 playFrames, AuraLaunchState* outConsumedState = nullptr);

/// @brief Parses playframes=<N> from argv and consumes /_aura/state/launch.json to credit playtime.
bool ProcessBootPlaytimeReturn(int argc, const char* const* argv, AuraLaunchState* outConsumedState = nullptr);

/// @brief Validates hotkeys, resolves save path via aura_resolve_save / aura_resolve_ds_slot_save_path,
///        ensures secondary save dirs, and atomically persists /_aura/state/launch.json.
bool PreparePicoLoaderNdsLaunch(
    const char* uid8,
    bool isOwner,
    const char* romPath,
    const char* gameCode4,
    const char* ownerSlotSaveOverride,
    u16 quickReturnMask,
    u16 igmMask,
    u16 rtsMask,
    char* outSavePath,
    size_t outSavePathSize,
    char* outError,
    size_t outErrorSize,
    u8 saveSlot = 0);
