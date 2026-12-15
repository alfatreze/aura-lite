#pragma once
#include <vector>
#include "core/String.h"
#include "services/settings/AppSettings.h"
#include "SdFolderSortType.h"
#include "SdFolderSortDirection.h"

class SdFolderFilterSortParams
{
public:
    SdFolderSortType sortType = SdFolderSortType::Name;
    SdFolderSortDirection sortDirection = SdFolderSortDirection::Ascending;
    bool includeHiddenFiles = false;
    bool preserveOrder = false;
    const char* currentFolderPath = nullptr;
    const char* searchQuery = nullptr;
    const std::vector<String<char, 256>>* hiddenPaths = nullptr;
    const std::vector<GameEntryMeta>* gameMeta = nullptr;

    SdFolderFilterSortParams() { }

    SdFolderFilterSortParams(SdFolderSortType sortType, SdFolderSortDirection sortDirection,
        bool includeHiddenFiles, bool preserveOrder = false)
        : sortType(sortType), sortDirection(sortDirection)
        , includeHiddenFiles(includeHiddenFiles), preserveOrder(preserveOrder) { }
};
