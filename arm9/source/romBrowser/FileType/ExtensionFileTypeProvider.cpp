#include "common.h"
#include <string.h>
#include "core/mini-printf.h"
#include "fat/ff.h"
#include "UnknownFileType.h"
#include "Nds/NdsFileType.h"
#include "Gba/GbaFileType.h"
#include "Text/TextFileType.h"
#include "Image/ImageFileType.h"
#include "ExtensionFileTypeProvider.h"

namespace
{
    bool isNdsExtension(const char* extension)
    {
        return !strcasecmp(extension, "nds")
            || !strcasecmp(extension, "srl")
            || !strcasecmp(extension, "dsi");
    }

    bool isTextExtension(const char* extension)
    {
        return !strcasecmp(extension, "txt")
            || !strcasecmp(extension, "md")
            || !strcasecmp(extension, "nfo")
            || !strcasecmp(extension, "log")
            || !strcasecmp(extension, "cfg")
            || !strcasecmp(extension, "ini");
    }

    bool isImageExtension(const char* extension)
    {
        return !strcasecmp(extension, "bmp");
    }

    bool isGbaExtension(const char* extension)
    {
        return !strcasecmp(extension, "gba")
            || !strcasecmp(extension, "agb");
    }

    struct ExtlinkCandidate
    {
        const char* ext;
        const char* candidates[4];
    };

    constexpr ExtlinkCandidate EXTLINK_DEFAULTS[] =
    {
        { "gba", { "/_pico/extlink/gba.nds", "/_pico/emulators/GBARunner3.nds", "/_pico/emulators/GBARunner2.nds", "/_pico/GBARunner3.nds" } },
        { "agb", { "/_pico/extlink/agb.nds", "/_pico/emulators/GBARunner3.nds", "/_pico/emulators/GBARunner2.nds", "/_pico/GBARunner2.nds" } },
        { "gb",  { "/_pico/extlink/gb.nds",  "/_pico/emulators/gameyob.nds",    "/_pico/gameyob.nds",              nullptr } },
        { "gbc", { "/_pico/extlink/gbc.nds", "/_pico/emulators/gameyob.nds",    "/_pico/gameyob.nds",              nullptr } },
        { "nes", { "/_pico/extlink/nes.nds", "/_pico/emulators/nesDS.nds",      "/_pico/nesDS.nds",                nullptr } },
        { "sfc", { "/_pico/extlink/sfc.nds", "/_pico/emulators/SNEmulDS.nds",   "/_pico/SNEmulDS.nds",             nullptr } },
        { "smc", { "/_pico/extlink/smc.nds", "/_pico/emulators/SNEmulDS.nds",   "/_pico/SNEmulDS.nds",             nullptr } },
        { "sms", { "/_pico/extlink/sms.nds", "/_pico/emulators/S8DS.nds",       nullptr,                           nullptr } },
        { "gg",  { "/_pico/extlink/gg.nds",  "/_pico/emulators/S8DS.nds",       nullptr,                           nullptr } },
        { "md",  { "/_pico/extlink/md.nds",  "/_pico/emulators/jEnesisDS.nds",  nullptr,                           nullptr } },
        { "gen", { "/_pico/extlink/gen.nds", "/_pico/emulators/jEnesisDS.nds",  nullptr,                           nullptr } },
        { "pce", { "/_pico/extlink/pce.nds", "/_pico/emulators/NitroGrafx.nds", nullptr,                           nullptr } }
    };

    bool hasExplicitAssociation(const AppSettings& appSettings, const char* ext)
    {
        for (u32 i = 0; i < appSettings.numberOfFileAssociations; ++i)
        {
            if (strcasecmp(appSettings.fileAssociations[i].extension.GetString(), ext) == 0)
                return true;
        }
        return false;
    }

    const char* findExistingPath(const char* const* candidates, u32 count)
    {
        FILINFO fi;
        for (u32 i = 0; i < count; ++i)
        {
            if (candidates[i] && f_stat(candidates[i], &fi) == FR_OK && !(fi.fattrib & AM_DIR))
                return candidates[i];
        }
        return nullptr;
    }
}

ExtensionFileTypeProvider::ExtensionFileTypeProvider(const AppSettings& appSettings)
    : _appSettings(appSettings)
{
    _customFileTypes = std::make_unique_for_overwrite<CustomFileType[]>(appSettings.numberOfFileAssociations);
    for (u32 i = 0; i < appSettings.numberOfFileAssociations; i++)
    {
        const FileType* baseFileType = nullptr;
        if (isGbaExtension(appSettings.fileAssociations[i].extension))
        {
            baseFileType = &GbaFileType::sInstance;
        }
        _customFileTypes[i] = CustomFileType(&appSettings.fileAssociations[i], baseFileType);
    }

    constexpr u32 kCandidateCount = sizeof(EXTLINK_DEFAULTS) / sizeof(EXTLINK_DEFAULTS[0]);
    _autoAssociations.reserve(kCandidateCount);
    _autoCustomFileTypes.reserve(kCandidateCount);

    for (const auto& item : EXTLINK_DEFAULTS)
    {
        if (hasExplicitAssociation(appSettings, item.ext))
            continue;

        const char* found = findExistingPath(item.candidates, 4);
        if (found)
        {
            _autoAssociations.emplace_back(item.ext, found);
        }
    }

    for (const auto& assoc : _autoAssociations)
    {
        const FileType* baseFileType = isGbaExtension(assoc.extension.GetString())
            ? &GbaFileType::sInstance
            : nullptr;
        _autoCustomFileTypes.emplace_back(&assoc, baseFileType);
    }
}

const FileType* ExtensionFileTypeProvider::GetFileType(const TCHAR* path) const
{
    const char* extension = strrchr(path, '.');
    if (extension)
    {
        extension++; // skip over dot

        if (isNdsExtension(extension))
        {
            return &NdsFileType::sInstance;
        }

        for (u32 i = 0; i < _appSettings.numberOfFileAssociations; i++)
        {
            if (!strcasecmp(extension, _customFileTypes[i].GetShortName()))
            {
                return &_customFileTypes[i];
            }
        }

        for (u32 i = 0; i < _autoAssociations.size(); i++)
        {
            if (!strcasecmp(extension, _autoAssociations[i].extension.GetString()))
            {
                return &_autoCustomFileTypes[i];
            }
        }

        if (isTextExtension(extension))
        {
            return &TextFileType::sInstance;
        }

        if (isImageExtension(extension))
        {
            return &ImageFileType::sInstance;
        }
    }

    return &UnknownFileType::sInstance;
}
