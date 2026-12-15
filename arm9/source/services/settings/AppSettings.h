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
    u8 saveSlot = 0;
    bool cheatsEnabled = true;
};

class AppSettings
{
public:
    static constexpr u32 MAX_FAVORITES = 64;
    static constexpr u32 MAX_RECENT = 24;
    static constexpr u32 MAX_HIDDEN = 64;
    static constexpr u32 MAX_GAME_META = 96;

    String<char, 16> language = "english";
    String<char, 64> theme = "sakura";
    String<char, 256> lastUsedFilePath = "";
    RomBrowserDisplaySettings romBrowserDisplaySettings;

    // Sakura Infinite personalization & power-user options
    u8 accentPreset = 0;      // 0 = Theme Default, 1..5 curated accents
    u8 darkModeOverride = 0;  // 0 = Auto, 1 = Force Dark, 2 = Force Light
    u8 petalDensity = 2;      // 0 = Off, 1 = Subtle, 2 = Normal, 3 = Abundant
    bool uiSoundsEnabled = true;
    bool bgmEnabled = true;
    bool cleanFilenames = true;
    bool showCalendar = true;
    bool kioskMode = false;

    std::vector<String<char, 256>> favorites;
    std::vector<String<char, 256>> recentFiles;
    std::vector<String<char, 256>> hiddenPaths;
    std::vector<GameEntryMeta> gameMeta;

    std::unique_ptr<FileAssociation[]> fileAssociations;
    u32 numberOfFileAssociations = 0;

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
        if (auto* existing = FindGameMeta(fullPath))
            return *existing;

        if (gameMeta.size() >= MAX_GAME_META)
        {
            // Evict least-played entry with default flags if possible
            auto evictIt = gameMeta.begin();
            for (auto it = gameMeta.begin(); it != gameMeta.end(); ++it)
            {
                if (it->playCount < evictIt->playCount)
                    evictIt = it;
            }
            gameMeta.erase(evictIt);
        }
        gameMeta.emplace_back();
        gameMeta.back().path = fullPath;
        return gameMeta.back();
    }
};
