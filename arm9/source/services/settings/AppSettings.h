#pragma once
#include <memory>
#include <string.h>
#include <vector>
#include "core/String.h"
#include "RomBrowserDisplaySettings.h"
#include "FileAssociation.h"

struct GameEntryMeta
{
    String<char, 256> path;
    u16 playCount = 0;
    u16 firstPlayedDate = 0;
    u16 lastPlayedDate = 0;
    u8 saveSlot = 0;
    bool cheatsEnabled = true;
    bool unwrapped = false;
    bool giftWrapped = false;
    // In-memory only. Legacy settings keep their original, unattributed count.
    bool hasProfileCount = false;
    u16 profileCount = 0;
    u16 VisiblePlayCount() const { return hasProfileCount ? profileCount : playCount; }
};

struct DailyPlayEntry
{
    u16 packedDate = 0;
    u16 launches = 0;
};

class AppSettings
{
public:
    static constexpr u32 MAX_FAVORITES = 256;
    static constexpr u32 MAX_RECENT = 24;
    static constexpr u32 MAX_HIDDEN = 64;
    static constexpr u32 MAX_GAME_META = 96;
    static constexpr u32 MAX_DAILY_LOG = 32;

    static constexpr u16 PackDate(u16 year, u8 month, u8 day)
    {
        if (year < 2000 || year > 2127 || month < 1 || month > 12 || day < 1 || day > 31)
            return 0;
        return static_cast<u16>(((year - 2000) << 9) | ((month & 0x0F) << 5) | (day & 0x1F));
    }

    static constexpr void UnpackDate(u16 packed, u16& year, u8& month, u8& day)
    {
        year = static_cast<u16>(2000 + ((packed >> 9) & 0x7F));
        month = static_cast<u8>((packed >> 5) & 0x0F);
        day = static_cast<u8>(packed & 0x1F);
    }

    static constexpr u8 DaysInMonth(u16 year, u8 month)
    {
        constexpr u8 DAYS[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
        if (month < 1 || month > 12)
            return 30;
        u8 d = DAYS[month - 1];
        if (month == 2 && (year % 4 == 0 && (year % 100 != 0 || year % 400 == 0)))
            d = 29;
        return d;
    }

    static constexpr void StepDateBack(u16& year, u8& month, u8& day)
    {
        if (day > 1)
        {
            day--;
            return;
        }
        if (month > 1)
        {
            month--;
            day = DaysInMonth(year, month);
            return;
        }
        if (year > 2000)
            year--;
        month = 12;
        day = 31;
    }

    u16 ResolveActivityAnchorDate(u16 rtcYear, u8 rtcMonth, u8 rtcDay) const
    {
        u16 anchorPacked = PackDate(rtcYear, rtcMonth, rtcDay);
        u16 rtcWin[14] { };
        u16 ty = rtcYear;
        u8 tm = rtcMonth;
        u8 td = rtcDay;
        for (int i = 13; i >= 0; --i)
        {
            rtcWin[i] = PackDate(ty, tm, td);
            StepDateBack(ty, tm, td);
        }

        bool rtcHasHit = false;
        u16 maxLoggedDate = 0;
        for (const auto& dl : dailyLog)
        {
            if (dl.launches == 0)
                continue;
            if (dl.packedDate > maxLoggedDate)
                maxLoggedDate = dl.packedDate;
            for (int i = 0; i < 14; ++i)
            {
                if (rtcWin[i] == dl.packedDate)
                    rtcHasHit = true;
            }
        }
        return (!rtcHasHit && maxLoggedDate > 0) ? maxLoggedDate : anchorPacked;
    }

    String<char, 16> language = "english";
    String<char, 64> theme = "sakura";
    String<char, 256> lastUsedFilePath = "";
    RomBrowserDisplaySettings romBrowserDisplaySettings;

    // Sakura Infinite personalization & power-user options
    u8 accentPreset = 0;      // 0 = Theme Default, 1..5 curated accents
    u8 darkModeOverride = 0;  // 0 = Auto, 1 = Force Dark, 2 = Force Light
    u8 petalDensity = 2;      // 0 = Off, 1 = Subtle, 2 = Normal, 3 = Abundant
    u8 gridRows = 3;          // 3DS HOME Menu zoom level (1..3 rows in horizontal grid)
    u8 themeShuffleMode = 0;  // 0 = Off, 1 = Accent on boot, 2 = Theme on boot
    bool giftWrapMode = false; // Show unplayed titles wrapped like 3DS gifts
    bool uiSoundsEnabled = true;
    bool bgmEnabled = true;
    bool cleanFilenames = true;
    bool showCalendar = true;
    bool kioskMode = false;
    bool autoDayNight = false;
    String<char, 64> dayTheme = "sakura-light";
    String<char, 64> nightTheme = "sakura";
    u8 dayStartHour = 7;
    u8 nightStartHour = 19;
    String<char, 48> backdropFxId = "sakura-drift";
    bool reducedMotion = false;

    enum class DsBackdropFxMode : u8
    {
        SakuraDrift = 0,
        SilkWave = 1,
        StarlightBokeh = 2,
        Calm = 3,
    };

    static DsBackdropFxMode ResolveDsBackdropFx(const char* rawId, bool reduceMotion)
    {
        if (reduceMotion)
            return DsBackdropFxMode::Calm;
        if (!rawId || rawId[0] == 0)
            return DsBackdropFxMode::SakuraDrift;
        if (strcasecmp(rawId, "silk-wave") == 0)
            return DsBackdropFxMode::SilkWave;
        if (strcasecmp(rawId, "starlight-bokeh") == 0)
            return DsBackdropFxMode::StarlightBokeh;
        if (strcasecmp(rawId, "calm") == 0)
            return DsBackdropFxMode::Calm;
        // Graceful dsFallback for 3DS-only IDs (prism-rays, aurora-mesh) or unknown IDs.
        return DsBackdropFxMode::SakuraDrift;
    }

    static const char* DsBackdropFxId(DsBackdropFxMode mode)
    {
        switch (mode)
        {
            case DsBackdropFxMode::SilkWave:       return "silk-wave";
            case DsBackdropFxMode::StarlightBokeh: return "starlight-bokeh";
            case DsBackdropFxMode::Calm:           return "calm";
            case DsBackdropFxMode::SakuraDrift:
            default:                               return "sakura-drift";
        }
    }

    static const char* DsBackdropFxLabel(DsBackdropFxMode mode)
    {
        switch (mode)
        {
            case DsBackdropFxMode::SilkWave:       return "Silk";
            case DsBackdropFxMode::StarlightBokeh: return "Bokeh";
            case DsBackdropFxMode::Calm:           return "Calm";
            case DsBackdropFxMode::SakuraDrift:
            default:                               return "Sakura";
        }
    }

    void ApplyProfileVisualOverrides(const char* profileThemeId, const char* profileBackdropFxId)
    {
        if (profileThemeId && profileThemeId[0] != '\0')
            theme = profileThemeId;
        if (profileBackdropFxId && profileBackdropFxId[0] != '\0')
            backdropFxId = profileBackdropFxId;
        // Single authoritative reducedMotion preference is never cleared on profile switch/boot.
    }

    const char* ResolveActiveThemeForHour(u8 rtcHour) const
    {
        if (!autoDayNight)
            return theme.GetString();
        u8 h = static_cast<u8>(rtcHour % 24);
        bool isDay = (dayStartHour == nightStartHour)
            ? true
            : ((dayStartHour < nightStartHour)
                ? (h >= dayStartHour && h < nightStartHour)
                : (h >= dayStartHour || h < nightStartHour));
        const char* chosen = isDay ? dayTheme.GetString() : nightTheme.GetString();
        return (chosen && chosen[0] != 0) ? chosen : theme.GetString();
    }

    std::vector<String<char, 256>> favorites;
    std::vector<String<char, 256>> recentFiles;
    std::vector<String<char, 256>> hiddenPaths;
    std::vector<GameEntryMeta> gameMeta;
    std::vector<DailyPlayEntry> dailyLog;

    std::unique_ptr<FileAssociation[]> fileAssociations;
    u32 numberOfFileAssociations = 0;

    void RecordDailyLaunch(u16 packedDate)
    {
        if (packedDate == 0)
            return;
        for (auto& e : dailyLog)
        {
            if (e.packedDate == packedDate)
            {
                if (e.launches < 65000)
                    e.launches++;
                return;
            }
        }
        if (dailyLog.size() >= MAX_DAILY_LOG)
        {
            auto oldest = dailyLog.begin();
            for (auto it = dailyLog.begin(); it != dailyLog.end(); ++it)
            {
                if (it->packedDate < oldest->packedDate)
                    oldest = it;
            }
            dailyLog.erase(oldest);
        }
        dailyLog.push_back({ packedDate, 1 });
    }

    const GameEntryMeta* FindGameMeta(const char* fullPath) const
    {
        if (!fullPath || fullPath[0] == 0)
            return nullptr;
        for (const auto& entry : gameMeta)
        {
            if (strcasecmp(entry.path.GetString(), fullPath) == 0)
                return &entry;
        }
        return nullptr;
    }

    GameEntryMeta* FindGameMeta(const char* fullPath)
    {
        return const_cast<GameEntryMeta*>(
            const_cast<const AppSettings*>(this)->FindGameMeta(fullPath));
    }

    GameEntryMeta& GetOrCreateGameMeta(const char* fullPath)
    {
        if (!fullPath || fullPath[0] == 0)
        {
            static GameEntryMeta sEmptyMeta{};
            sEmptyMeta = GameEntryMeta{};
            return sEmptyMeta;
        }

        if (auto* existing = FindGameMeta(fullPath))
            return *existing;

        if (gameMeta.size() >= MAX_GAME_META)
        {
            // Evict least-played entry with default flags if possible
            auto isDefaultFlags = [](const GameEntryMeta& m)
            {
                return m.saveSlot == 0 && m.cheatsEnabled && !m.giftWrapped;
            };
            auto evictIt = gameMeta.end();
            for (auto it = gameMeta.begin(); it != gameMeta.end(); ++it)
            {
                if (!isDefaultFlags(*it))
                    continue;
                if (evictIt == gameMeta.end() || it->playCount < evictIt->playCount)
                    evictIt = it;
            }
            if (evictIt == gameMeta.end())
            {
                evictIt = gameMeta.begin();
                for (auto it = gameMeta.begin(); it != gameMeta.end(); ++it)
                {
                    if (it->playCount < evictIt->playCount)
                        evictIt = it;
                }
            }
            gameMeta.erase(evictIt);
        }
        gameMeta.emplace_back();
        gameMeta.back().path = fullPath;
        return gameMeta.back();
    }
};
