#pragma once

#include <nds/ndstypes.h>
#include <libtwl/rtos/rtosMutex.h>
#include <stddef.h>
#include <string>
#include <string_view>
#include <vector>
#pragma push_macro("snprintf")
#undef snprintf
#include "aura/profiles.hpp"
#pragma pop_macro("snprintf")
#include "core/String.h"

enum class MoveSaveOutcome : u8
{
    Failed = 0,
    Copied,
    Moved,
    MovedSourceRetained
};

enum class ProfileFavoritesLoadStatus : u8
{
    Loaded = 0,
    Missing,
    CorruptOrIoError
};

struct SharedSaveStatus
{
    bool isDsiWare = false;
    bool isHomebrew = false;
    bool isVerifiedNdsSave = true;
    bool isSharedSave = false;
    const char* label = "";
};

/// @brief Pure-ASCII multi-profile service backed by /_aura/profiles/profiles.json
///        and /_aura/p/<uid8>/profile.json with crash-safe FatFs .part/.bak writes.
class ProfileService
{
public:
    ProfileService();

    bool Load();
    bool Save() const;

    bool WasAutoSeeded() const { return _autoSeeded; }
    bool IsManifestCorrupt() const { return _manifestCorrupt; }
    aura::ManifestLoadStatus GetManifestLoadStatus() const { return _manifestLoadStatus; }
    bool ResetCorruptManifestToDefault();
    size_t GetProfileCount() const { return _manifest.profiles.size(); }
    const aura::ProfilesManifest& GetManifest() const { return _manifest; }
    const std::vector<aura::UserProfile>& GetProfiles() const { return _manifest.profiles; }

    const aura::UserProfile& GetActiveProfile() const;
    aura::UserProfile& GetMutableActiveProfile();
    const aura::UserProfile* FindProfile(std::string_view uid8) const;
    aura::UserProfile* FindMutableProfile(std::string_view uid8);
    const aura::UserProfile* PeekNextProfile() const;

    bool CycleActiveProfile(std::string_view pinAttempt = "");
    bool SwitchProfile(std::string_view uid8, std::string_view pinAttempt = "");
    bool CreateProfile(
        std::string_view name,
        uint8_t avatarId,
        std::string_view pinCombo = "",
        aura::UserProfile* outCreated = nullptr);
    bool VerifyActivePinAttempt(std::string_view attempt) const;
    bool VerifyPinForProfile(std::string_view uid8, std::string_view attempt) const;

    bool HasProfileFavoritesFile(std::string_view uid8) const;
    ProfileFavoritesLoadStatus LoadProfileFavoritesDetailed(
        std::string_view uid8,
        std::vector<String<char, 256>>& outFavorites) const;
    bool LoadProfileFavorites(std::string_view uid8, std::vector<String<char, 256>>& outFavorites) const;
    bool SaveProfileFavorites(std::string_view uid8, const std::vector<String<char, 256>>& favorites) const;
    bool SaveProfileFavoritesMerged(
        std::string_view uid8,
        const std::vector<String<char, 256>>& favorites,
        const std::vector<String<char, 256>>& removedKeys = {}) const;

    static bool IsOwnerUid(std::string_view uid8);
    static bool ResolveEffectiveDsSavePath(
        bool isOwner,
        const char* uid8,
        const char* gameCode4,
        const char* romPath,
        char* outPath,
        size_t outPathSize);

    static MoveSaveOutcome CopyOrMoveDsSaveDetailed(
        const char* romPath,
        const char* gameCode,
        const char* fromUid,
        const char* toUid,
        bool moveFile,
        u8 saveSlot = 0);

    static MoveSaveOutcome GetLastMoveResult();
    static const char* FormatMoveSaveOutcome(MoveSaveOutcome outcome);

    static bool CopyOrMoveDsSaveBetweenProfiles(
        const char* romPath,
        const char* gameCode,
        const char* fromUid,
        const char* toUid,
        bool moveFile,
        u8 saveSlot = 0);

    static SharedSaveStatus EvaluateSharedSaveStatus(
        bool isNdsRom,
        bool isDsiWare,
        bool isHomebrew,
        bool isCartOrNand,
        bool isVerifiedNdsSave);

    static SharedSaveStatus InspectRomSharedSaveStatus(const char* romPath, bool isNdsRom);
    static const char* GetSharedSaveIndicatorLabel(bool isSharedSave);

private:
    aura::ProfilesManifest _manifest;
    bool _autoSeeded = false;
    bool _manifestCorrupt = false;
    aura::ManifestLoadStatus _manifestLoadStatus = aura::ManifestLoadStatus::Missing;
    mutable rtos_mutex_t _mutex{};

    void EnsureValidManifest();
};
