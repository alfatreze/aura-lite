#include "common.h"
#include <memory>
#include "json/ArduinoJson.h"
#include "AppSettings.h"
#include "core/mini-printf.h"
#include "fat/File.h"
#include "JsonAppSettingsSerializer.h"

#pragma GCC optimize("Os")

#define JSON_RESERVED_SIZE  49152

#define KEY_LANGUAGE                 "language"
#define KEY_ROM_BROWSER_LAYOUT       "romBrowserLayout"
#define KEY_ROM_BROWSER_SORT_MODE    "romBrowserSortMode"
#define KEY_THEME                    "theme"
#define KEY_LAST_USED_FILE_PATH      "lastUsedFilePath"
#define KEY_ACCENT_PRESET            "accentPreset"
#define KEY_DARK_MODE_OVERRIDE       "darkModeOverride"
#define KEY_PETAL_DENSITY            "petalDensity"
#define KEY_GRID_ROWS                "gridRows"
#define KEY_THEME_SHUFFLE_MODE       "themeShuffleMode"
#define KEY_GIFT_WRAP_MODE           "giftWrapMode"
#define KEY_UI_SOUNDS_ENABLED        "uiSoundsEnabled"
#define KEY_BGM_ENABLED              "bgmEnabled"
#define KEY_CLEAN_FILENAMES          "cleanFilenames"
#define KEY_SHOW_CALENDAR            "showCalendar"
#define KEY_KIOSK_MODE               "kioskMode"
#define KEY_AUTO_DAY_NIGHT           "autoDayNight"
#define KEY_DAY_THEME                "dayTheme"
#define KEY_NIGHT_THEME              "nightTheme"
#define KEY_DAY_START_HOUR           "dayStartHour"
#define KEY_NIGHT_START_HOUR         "nightStartHour"
#define KEY_BACKDROP_FX_ID           "backdropFxId"
#define KEY_REDUCED_MOTION           "reducedMotion"
#define KEY_FAVORITES                "favorites"
#define KEY_RECENT_FILES             "recentFiles"
#define KEY_HIDDEN_PATHS             "hiddenPaths"
#define KEY_GAME_META                "gameMeta"
#define KEY_DAILY_LOG                "dailyLog"
#define KEY_META_PATH                "path"
#define KEY_META_PLAY_COUNT          "playCount"
#define KEY_META_FIRST_PLAYED        "firstPlayed"
#define KEY_META_LAST_PLAYED         "lastPlayed"
#define KEY_META_SAVE_SLOT           "saveSlot"
#define KEY_META_CHEATS_ENABLED      "cheatsEnabled"
#define KEY_META_UNWRAPPED           "unwrapped"
#define KEY_META_GIFT_WRAPPED        "giftWrapped"
#define KEY_FILE_ASSOCIATIONS        "fileAssociations"
#define KEY_FILE_ASSOCIATIONS_APPLICATION_PATH  "appPath"

static const char* serializeRomBrowserLayout(RomBrowserLayout romBrowserLayout)
{
    switch (romBrowserLayout)
    {
        case RomBrowserLayout::HorizontalIconGrid:
            return "HorizontalIconGrid";
        case RomBrowserLayout::VerticalIconGrid:
            return "VerticalIconGrid";
        case RomBrowserLayout::BannerList:
            return "BannerList";
        case RomBrowserLayout::FileList:
            return "FileList";
        case RomBrowserLayout::CoverFlow:
            return "CoverFlow";
        default:
            return "";
    }
}

static bool tryParseRomBrowserLayout(
    const char* romBrowserLayoutString, RomBrowserLayout& romBrowserLayout)
{
    if (!romBrowserLayoutString)
        return false;

    if (!strcasecmp(romBrowserLayoutString, "HorizontalIconGrid"))
        romBrowserLayout = RomBrowserLayout::HorizontalIconGrid;
    else if (!strcasecmp(romBrowserLayoutString, "VerticalIconGrid"))
        romBrowserLayout = RomBrowserLayout::VerticalIconGrid;
    else if (!strcasecmp(romBrowserLayoutString, "BannerList"))
        romBrowserLayout = RomBrowserLayout::BannerList;
    else if (!strcasecmp(romBrowserLayoutString, "FileList"))
        romBrowserLayout = RomBrowserLayout::FileList;
    else if (!strcasecmp(romBrowserLayoutString, "CoverFlow"))
        romBrowserLayout = RomBrowserLayout::CoverFlow;
    else
        return false;

    return true;
}

static const char* serializeRomBrowserSortMode(RomBrowserSortMode romBrowserSortMode)
{
    switch (romBrowserSortMode)
    {
        case RomBrowserSortMode::NameAscending:
            return "NameAscending";
        case RomBrowserSortMode::NameDescending:
            return "NameDescending";
        case RomBrowserSortMode::LastModified:
            return "LastModified";
        case RomBrowserSortMode::MostPlayed:
            return "MostPlayed";
        default:
            return "";
    }
}

static bool tryParseRomBrowserSortMode(
    const char* romBrowserDisplayModeString, RomBrowserSortMode& romBrowserSortMode)
{
    if (!romBrowserDisplayModeString)
        return false;

    if (!strcasecmp(romBrowserDisplayModeString, "NameAscending"))
        romBrowserSortMode = RomBrowserSortMode::NameAscending;
    else if (!strcasecmp(romBrowserDisplayModeString, "NameDescending"))
        romBrowserSortMode = RomBrowserSortMode::NameDescending;
    else if (!strcasecmp(romBrowserDisplayModeString, "LastModified"))
        romBrowserSortMode = RomBrowserSortMode::LastModified;
    else if (!strcasecmp(romBrowserDisplayModeString, "MostPlayed"))
        romBrowserSortMode = RomBrowserSortMode::MostPlayed;
    else
        return false;

    return true;
}

static bool tryParseFileAssociations(const JsonObjectConst& json, AppSettings* appSettings)
{
    if (json.isNull())
    {
        return false;
    }

    appSettings->fileAssociations = std::make_unique_for_overwrite<FileAssociation[]>(json.size());
    int i = 0;
    for (auto item : json)
    {
        auto extension = item.key().c_str();
        auto appPath = item.value()[KEY_FILE_ASSOCIATIONS_APPLICATION_PATH].as<const char*>();
        appSettings->fileAssociations[i++] = FileAssociation(extension, appPath);
    }
    appSettings->numberOfFileAssociations = i;
    return true;
}

static void serializeFileAssociations(DynamicJsonDocument& json, const AppSettings* appSettings)
{
    auto jsonObject = json[KEY_FILE_ASSOCIATIONS].to<JsonObject>();
    for (u32 i = 0; i < appSettings->numberOfFileAssociations; i++)
    {
        const auto& fileAssociation = appSettings->fileAssociations[i];
        auto jsonAssociation = jsonObject[fileAssociation.extension.GetString()].to<JsonObject>();
        jsonAssociation[KEY_FILE_ASSOCIATIONS_APPLICATION_PATH] = fileAssociation.applicationPath.GetString();
    }
}

static void serializePathArray(DynamicJsonDocument& json, const char* key,
    const std::vector<String<char, 256>>& paths)
{
    auto array = json[key].to<JsonArray>();
    for (const auto& path : paths)
    {
        if (path.GetString()[0] != 0)
            array.add(path.GetString());
    }
}

static void parsePathArray(const JsonArrayConst& array, std::vector<String<char, 256>>& outPaths, u32 maxCount)
{
    outPaths.clear();
    if (array.isNull())
        return;

    for (auto entry : array)
    {
        if (outPaths.size() >= maxCount)
            break;

        const char* str = entry.as<const char*>();
        if (str && str[0] != 0)
        {
            outPaths.emplace_back(str);
        }
    }
}

static void serializeGameMeta(DynamicJsonDocument& json, const std::vector<GameEntryMeta>& gameMeta)
{
    auto array = json[KEY_GAME_META].to<JsonArray>();
    for (const auto& entry : gameMeta)
    {
        if (entry.path.GetString()[0] == 0)
            continue;
        if (entry.playCount == 0 && entry.saveSlot == 0 && entry.cheatsEnabled &&
            entry.firstPlayedDate == 0 && entry.lastPlayedDate == 0 &&
            !entry.unwrapped && !entry.giftWrapped)
        {
            continue;
        }
        auto obj = array.createNestedObject();
        obj[KEY_META_PATH] = entry.path.GetString();
        obj[KEY_META_PLAY_COUNT] = entry.playCount;
        obj[KEY_META_SAVE_SLOT] = entry.saveSlot;
        obj[KEY_META_CHEATS_ENABLED] = entry.cheatsEnabled;
        if (entry.firstPlayedDate != 0)
            obj[KEY_META_FIRST_PLAYED] = entry.firstPlayedDate;
        if (entry.lastPlayedDate != 0)
            obj[KEY_META_LAST_PLAYED] = entry.lastPlayedDate;
        if (entry.unwrapped)
            obj[KEY_META_UNWRAPPED] = true;
        if (entry.giftWrapped)
            obj[KEY_META_GIFT_WRAPPED] = true;
    }
}

static void parseGameMeta(const JsonArrayConst& array, std::vector<GameEntryMeta>& outMeta)
{
    outMeta.clear();
    if (array.isNull())
        return;

    for (auto entry : array)
    {
        if (outMeta.size() >= AppSettings::MAX_GAME_META)
            break;
        const char* path = entry[KEY_META_PATH].as<const char*>();
        if (!path || path[0] == 0)
            continue;
        outMeta.emplace_back();
        auto& item = outMeta.back();
        item.path = path;
        item.playCount = entry[KEY_META_PLAY_COUNT] | static_cast<u16>(0);
        item.firstPlayedDate = entry[KEY_META_FIRST_PLAYED] | static_cast<u16>(0);
        item.lastPlayedDate = entry[KEY_META_LAST_PLAYED] | static_cast<u16>(0);
        item.saveSlot = static_cast<u8>((entry[KEY_META_SAVE_SLOT] | 0) & 3);
        item.cheatsEnabled = entry[KEY_META_CHEATS_ENABLED] | true;
        item.unwrapped = entry[KEY_META_UNWRAPPED] | false;
        item.giftWrapped = entry[KEY_META_GIFT_WRAPPED] | false;
    }
}

static void serializeDailyLog(DynamicJsonDocument& json, const std::vector<DailyPlayEntry>& dailyLog)
{
    auto array = json[KEY_DAILY_LOG].to<JsonArray>();
    for (const auto& entry : dailyLog)
    {
        if (entry.packedDate == 0 || entry.launches == 0)
            continue;
        auto obj = array.createNestedObject();
        obj["d"] = entry.packedDate;
        obj["n"] = entry.launches;
    }
}

static void parseDailyLog(const JsonArrayConst& array, std::vector<DailyPlayEntry>& outLog)
{
    outLog.clear();
    if (array.isNull())
        return;

    for (auto entry : array)
    {
        if (outLog.size() >= AppSettings::MAX_DAILY_LOG)
            break;
        u16 d = entry["d"] | static_cast<u16>(0);
        u16 n = entry["n"] | static_cast<u16>(0);
        if (d != 0 && n > 0)
            outLog.push_back({ d, n });
    }
}

static std::unique_ptr<u8[]> writeJson(const AppSettings* appSettings, u32& length)
{
    DynamicJsonDocument json(JSON_RESERVED_SIZE);
    json[KEY_LANGUAGE] = appSettings->language.GetString();
    json[KEY_ROM_BROWSER_LAYOUT] = serializeRomBrowserLayout(appSettings->romBrowserDisplaySettings.layout);
    json[KEY_ROM_BROWSER_SORT_MODE] = serializeRomBrowserSortMode(appSettings->romBrowserDisplaySettings.sortMode);
    json[KEY_THEME] = appSettings->theme.GetString();
    json[KEY_LAST_USED_FILE_PATH] = appSettings->lastUsedFilePath.GetString();
    json[KEY_ACCENT_PRESET] = appSettings->accentPreset;
    json[KEY_DARK_MODE_OVERRIDE] = appSettings->darkModeOverride;
    json[KEY_PETAL_DENSITY] = appSettings->petalDensity;
    json[KEY_GRID_ROWS] = appSettings->gridRows;
    json[KEY_THEME_SHUFFLE_MODE] = appSettings->themeShuffleMode;
    json[KEY_GIFT_WRAP_MODE] = appSettings->giftWrapMode;
    json[KEY_UI_SOUNDS_ENABLED] = appSettings->uiSoundsEnabled;
    json[KEY_BGM_ENABLED] = appSettings->bgmEnabled;
    json[KEY_CLEAN_FILENAMES] = appSettings->cleanFilenames;
    json[KEY_SHOW_CALENDAR] = appSettings->showCalendar;
    json[KEY_KIOSK_MODE] = appSettings->kioskMode;
    json[KEY_AUTO_DAY_NIGHT] = appSettings->autoDayNight;
    json[KEY_DAY_THEME] = appSettings->dayTheme.GetString();
    json[KEY_NIGHT_THEME] = appSettings->nightTheme.GetString();
    json[KEY_DAY_START_HOUR] = appSettings->dayStartHour;
    json[KEY_NIGHT_START_HOUR] = appSettings->nightStartHour;
    json[KEY_BACKDROP_FX_ID] = appSettings->backdropFxId.GetString();
    json[KEY_REDUCED_MOTION] = appSettings->reducedMotion;
    serializePathArray(json, KEY_FAVORITES, appSettings->favorites);
    serializePathArray(json, KEY_RECENT_FILES, appSettings->recentFiles);
    serializePathArray(json, KEY_HIDDEN_PATHS, appSettings->hiddenPaths);
    serializeGameMeta(json, appSettings->gameMeta);
    serializeDailyLog(json, appSettings->dailyLog);
    serializeFileAssociations(json, appSettings);

    if (json.overflowed())
    {
        LOG_WARNING("AppSettings JSON capacity overflowed during serialize\n");
    }

    u32 outputSize = measureJsonPretty(json);
    std::unique_ptr<u8[]> fileData(new(cache_align) u8[outputSize]);

    serializeJsonPretty(json, fileData.get(), outputSize);

    length = outputSize;
    return fileData;
}

static void ensureParentDirectories(const char* filePath)
{
    if (!filePath) return;
    char buf[260]{};
    size_t len = strlen(filePath);
    if (len == 0 || len >= sizeof(buf)) return;
    memcpy(buf, filePath, len + 1);

    for (size_t i = 1; i < len; ++i)
    {
        if (buf[i] == '/')
        {
            buf[i] = 0;
            FILINFO st{};
            if (f_stat(buf, &st) != FR_OK)
                f_mkdir(buf);
            buf[i] = '/';
        }
    }
}

void JsonAppSettingsSerializer::Serialize(const AppSettings* appSettings, const char* filePath) const
{
    u32 length = 0;
    std::unique_ptr<u8[]> fileData = writeJson(appSettings, length);
    if (!fileData || length == 0)
        return;

    ensureParentDirectories(filePath);

    TCHAR tmpPath[260];
    mini_snprintf(tmpPath, sizeof(tmpPath), "%s.tmp", filePath);

    bool wroteTemp = false;
    {
        const auto file = std::make_unique<File>();
        if (file->Open(tmpPath, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK)
        {
            u32 bytesWritten = 0;
            if (file->Write(fileData.get(), length, bytesWritten) == FR_OK && bytesWritten == length)
            {
                file->Sync();
                wroteTemp = true;
            }
        }
    }

    if (wroteTemp)
    {
        FILINFO existingInfo{};
        if (f_stat(filePath, &existingInfo) == FR_OK)
            f_unlink(filePath);
        if (f_rename(tmpPath, filePath) == FR_OK)
        {
            LOG_DEBUG("Settings file written\n");
            return;
        }
        f_unlink(tmpPath);
    }

    const auto file = std::make_unique<File>();
    if (file->Open(filePath, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
    {
        LOG_ERROR("Couldn't open settings file for writing\n");
        return;
    }

    u32 bytesWritten = 0;
    if (file->Write(fileData.get(), length, bytesWritten) != FR_OK || bytesWritten != length)
    {
        LOG_ERROR("Error while writing settings file\n");
        return;
    }
    file->Sync();

    LOG_DEBUG("Settings file written\n");
}

static void readJson(AppSettings* appSettings, const JsonDocument& json)
{
    appSettings->language = json[KEY_LANGUAGE] | appSettings->language.GetString();
    appSettings->theme = json[KEY_THEME] | appSettings->theme.GetString();
    appSettings->lastUsedFilePath = json[KEY_LAST_USED_FILE_PATH] | appSettings->lastUsedFilePath.GetString();
    int accent = json[KEY_ACCENT_PRESET] | static_cast<int>(appSettings->accentPreset);
    appSettings->accentPreset = static_cast<u8>(accent < 0 ? 0 : (accent > 5 ? 5 : accent));
    int darkMode = json[KEY_DARK_MODE_OVERRIDE] | static_cast<int>(appSettings->darkModeOverride);
    appSettings->darkModeOverride = static_cast<u8>(darkMode < 0 ? 0 : (darkMode > 2 ? 2 : darkMode));
    int petal = json[KEY_PETAL_DENSITY] | static_cast<int>(appSettings->petalDensity);
    appSettings->petalDensity = static_cast<u8>(petal < 0 ? 0 : (petal > 3 ? 3 : petal));
    int gridRows = json[KEY_GRID_ROWS] | static_cast<int>(appSettings->gridRows);
    appSettings->gridRows = static_cast<u8>(gridRows < 1 ? 1 : (gridRows > 3 ? 3 : gridRows));
    int shuffleMode = json[KEY_THEME_SHUFFLE_MODE] | static_cast<int>(appSettings->themeShuffleMode);
    appSettings->themeShuffleMode = static_cast<u8>(shuffleMode < 0 ? 0 : (shuffleMode > 2 ? 2 : shuffleMode));
    appSettings->giftWrapMode = json[KEY_GIFT_WRAP_MODE] | appSettings->giftWrapMode;
    appSettings->uiSoundsEnabled = json[KEY_UI_SOUNDS_ENABLED] | appSettings->uiSoundsEnabled;
    appSettings->bgmEnabled = json[KEY_BGM_ENABLED] | appSettings->bgmEnabled;
    appSettings->cleanFilenames = json[KEY_CLEAN_FILENAMES] | appSettings->cleanFilenames;
    appSettings->showCalendar = json[KEY_SHOW_CALENDAR] | appSettings->showCalendar;
    appSettings->kioskMode = json[KEY_KIOSK_MODE] | appSettings->kioskMode;
    appSettings->autoDayNight = json[KEY_AUTO_DAY_NIGHT] | appSettings->autoDayNight;
    appSettings->dayTheme = json[KEY_DAY_THEME] | appSettings->dayTheme.GetString();
    appSettings->nightTheme = json[KEY_NIGHT_THEME] | appSettings->nightTheme.GetString();
    int dsHr = json[KEY_DAY_START_HOUR] | static_cast<int>(appSettings->dayStartHour);
    appSettings->dayStartHour = static_cast<u8>((dsHr >= 0 && dsHr <= 23) ? dsHr : 7);
    int nsHr = json[KEY_NIGHT_START_HOUR] | static_cast<int>(appSettings->nightStartHour);
    appSettings->nightStartHour = static_cast<u8>((nsHr >= 0 && nsHr <= 23) ? nsHr : 19);
    appSettings->backdropFxId = json[KEY_BACKDROP_FX_ID] | appSettings->backdropFxId.GetString();
    appSettings->reducedMotion = json[KEY_REDUCED_MOTION] | appSettings->reducedMotion;

    RomBrowserLayout romBrowserLayout;
    if (tryParseRomBrowserLayout(json[KEY_ROM_BROWSER_LAYOUT].as<const char*>(),
            romBrowserLayout))
    {
        appSettings->romBrowserDisplaySettings.layout = romBrowserLayout;
    }
    RomBrowserSortMode romBrowserSortMode;
    if (tryParseRomBrowserSortMode(json[KEY_ROM_BROWSER_SORT_MODE].as<const char*>(),
            romBrowserSortMode))
    {
        appSettings->romBrowserDisplaySettings.sortMode = romBrowserSortMode;
    }

    parsePathArray(json[KEY_FAVORITES].as<JsonArrayConst>(), appSettings->favorites, AppSettings::MAX_FAVORITES);
    parsePathArray(json[KEY_RECENT_FILES].as<JsonArrayConst>(), appSettings->recentFiles, AppSettings::MAX_RECENT);
    parsePathArray(json[KEY_HIDDEN_PATHS].as<JsonArrayConst>(), appSettings->hiddenPaths, AppSettings::MAX_HIDDEN);
    parseGameMeta(json[KEY_GAME_META].as<JsonArrayConst>(), appSettings->gameMeta);
    parseDailyLog(json[KEY_DAILY_LOG].as<JsonArrayConst>(), appSettings->dailyLog);
    tryParseFileAssociations(json[KEY_FILE_ASSOCIATIONS], appSettings);
}

bool JsonAppSettingsSerializer::Deserialize(AppSettings* appSettings, const char* filePath) const
{
    const auto file = std::make_unique<File>();
    if (file->Open(filePath, FA_READ | FA_OPEN_EXISTING) != FR_OK)
        return false;

    u32 fileSize = file->GetSize();
    if (fileSize == 0)
        return false;

    std::unique_ptr<u8[]> fileData(new(cache_align) u8[fileSize]);
    u8* fileDataPtr = fileData.get();

    u32 bytesRead = 0;
    if (file->Read(fileDataPtr, fileSize, bytesRead) != FR_OK || bytesRead != fileSize)
        return false;

    DynamicJsonDocument json(JSON_RESERVED_SIZE);
    if (deserializeJson(json, fileDataPtr, fileSize) != DeserializationError::Ok)
        return false;

    readJson(appSettings, json);

    return true;
}