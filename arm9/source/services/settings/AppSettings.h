#pragma once
#include <memory>
#include <vector>
#include "core/String.h"
#include "RomBrowserDisplaySettings.h"
#include "FileAssociation.h"

class AppSettings
{
public:
    static constexpr u32 MAX_FAVORITES = 64;
    static constexpr u32 MAX_RECENT = 24;

    String<char, 16> language = "english";
    String<char, 64> theme = "sakura";
    String<char, 256> lastUsedFilePath = "";
    RomBrowserDisplaySettings romBrowserDisplaySettings;

    std::vector<String<char, 256>> favorites;
    std::vector<String<char, 256>> recentFiles;

    std::unique_ptr<FileAssociation[]> fileAssociations;
    u32 numberOfFileAssociations = 0;
};