#pragma once
#include <string.h>
#include "core/math/Rgb.h"
#include "services/settings/AppSettings.h"
#include "../ITheme.h"

/// @brief Shared preset resolution for Sakura Infinite accent palettes and dark/light overrides.
class SakuraColorPalette
{
public:
    static constexpr int PRESET_COUNT = 6;

    static constexpr const char* PRESET_NAMES[PRESET_COUNT] =
    {
        "Theme", "Sakura", "Indigo", "Matcha", "Amber", "Cobalt"
    };

    static constexpr const char* MODE_NAMES[3] =
    {
        "Auto", "Dark", "Light"
    };

    static constexpr const char* PETAL_NAMES[4] =
    {
        "Off", "Low", "Med", "High"
    };

    static constexpr const char* SHUFFLE_NAMES[3] =
    {
        "Off", "Accent", "Theme"
    };

    static constexpr Rgb<8, 8, 8> PRESET_COLORS[PRESET_COUNT] =
    {
        Rgb<8, 8, 8>(255, 141, 184), // 0: Theme default fallback
        Rgb<8, 8, 8>(255, 141, 184), // 1: Sakura Pink
        Rgb<8, 8, 8>(140, 158, 255), // 2: Midnight Indigo
        Rgb<8, 8, 8>(134, 214, 158), // 3: Matcha Green
        Rgb<8, 8, 8>(255, 184, 108), // 4: Sunset Amber
        Rgb<8, 8, 8>(110, 180, 255)  // 5: Classic DS Cobalt
    };

    static void Resolve(const AppSettings& settings, const ITheme& theme,
        Rgb<8, 8, 8>& outPrimary, bool& outDarkMode)
    {
        outPrimary = (settings.accentPreset > 0 && settings.accentPreset < PRESET_COUNT)
            ? PRESET_COLORS[settings.accentPreset]
            : theme.GetDefaultPrimaryColor();

        outDarkMode = (settings.darkModeOverride == 1)
            ? true
            : ((settings.darkModeOverride == 2) ? false : theme.GetDefaultDarkMode());
    }

    static bool IsLightThemeFolderName(const char* name)
    {
        if (!name || name[0] == 0)
            return false;
        if (strcasecmp(name, "light") == 0 ||
            strcasecmp(name, "matcha-cream") == 0 ||
            strcasecmp(name, "sunset-peach") == 0 ||
            strcasecmp(name, "lavender-mist") == 0 ||
            strcasecmp(name, "porcelain-mono") == 0)
            return true;
        size_t len = strlen(name);
        if (len >= 6)
        {
            const char* tail = name + (len - 6);
            if (strcasecmp(tail, "-light") == 0 || strcasecmp(tail, "_light") == 0 || strcasecmp(tail, " light") == 0)
                return true;
        }
        return false;
    }

    static Rgb<8, 8, 8> ContrastAccentInk(const Rgb<8, 8, 8>& raw, bool darkMode)
    {
        if (darkMode)
            return raw;
        return Rgb<8, 8, 8>(
            static_cast<u8>((static_cast<u16>(raw.r) * 145) / 255),
            static_cast<u8>((static_cast<u16>(raw.g) * 135) / 255),
            static_cast<u8>((static_cast<u16>(raw.b) * 145) / 255));
    }

    static void ResolveForStandalone(const AppSettings& settings,
        Rgb<8, 8, 8>& outPrimary, bool& outDarkMode)
    {
        outPrimary = (settings.accentPreset > 0 && settings.accentPreset < PRESET_COUNT)
            ? PRESET_COLORS[settings.accentPreset]
            : PRESET_COLORS[0];

        outDarkMode = (settings.darkModeOverride == 1)
            ? true
            : ((settings.darkModeOverride == 2)
                ? false
                : !IsLightThemeFolderName(settings.theme.GetString()));
    }
};
