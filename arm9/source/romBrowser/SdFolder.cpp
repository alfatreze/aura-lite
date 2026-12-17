#include "common.h"
#include <ctype.h>
#include <string.h>
#include <algorithm>
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "SdFolder.h"

namespace
{
    bool isJunkEntryName(const char* name)
    {
        if (!name || name[0] == 0)
            return true;
        if (name[0] == '.')
            return true;
        if (strcasecmp(name, "_pico") == 0)
            return true;
        if (strcasecmp(name, "System Volume Information") == 0)
            return true;
        if (strcasecmp(name, "$RECYCLE.BIN") == 0)
            return true;
        return false;
    }

    bool containsCaseInsensitive(const char* haystack, const char* needle)
    {
        if (!needle || needle[0] == 0)
            return true;
        if (!haystack)
            return false;

        for (const char* h = haystack; *h != 0; ++h)
        {
            const char* p = h;
            const char* n = needle;
            while (*p != 0 && *n != 0 &&
                tolower(static_cast<unsigned char>(*p)) == tolower(static_cast<unsigned char>(*n)))
            {
                ++p;
                ++n;
            }
            if (*n == 0)
                return true;
        }
        return false;
    }

    void buildItemFullPath(const FileInfo* file, const char* folderPath, char* outPath, u32 maxLen)
    {
        if (file->GetFullPath() && file->GetFullPath()[0] != 0)
        {
            StringUtil::Copy(outPath, file->GetFullPath(), maxLen);
            return;
        }
        if (!folderPath || folderPath[0] == 0 || strcmp(folderPath, "/") == 0)
        {
            mini_snprintf(outPath, maxLen, "/%s", file->GetFileName());
            return;
        }
        u32 folderLen = strlen(folderPath);
        while (folderLen > 1 && folderPath[folderLen - 1] == '/')
            folderLen--;
        if (folderLen == 1 && folderPath[0] == '/')
            mini_snprintf(outPath, maxLen, "/%s", file->GetFileName());
        else
            mini_snprintf(outPath, maxLen, "%.*s/%s", static_cast<int>(folderLen), folderPath, file->GetFileName());
    }

    bool isUserHidden(const FileInfo* file, const SdFolderFilterSortParams& params)
    {
        if (!params.hiddenPaths || params.hiddenPaths->empty())
            return false;

        char fullPath[256];
        buildItemFullPath(file, params.currentFolderPath, fullPath, sizeof(fullPath));
        for (const auto& hidden : *params.hiddenPaths)
        {
            if (strcasecmp(hidden.GetString(), fullPath) == 0)
                return true;
        }
        return false;
    }

    u16 getPlayCount(const FileInfo* file, const SdFolderFilterSortParams& params)
    {
        if (!params.gameMeta || params.gameMeta->empty())
            return 0;

        char fullPath[256];
        buildItemFullPath(file, params.currentFolderPath, fullPath, sizeof(fullPath));
        for (const auto& meta : *params.gameMeta)
        {
            if (strcasecmp(meta.path.GetString(), fullPath) == 0)
                return meta.VisiblePlayCount();
        }
        return 0;
    }
}

SdFolder::SdFolder(FileInfo** files, int fileCount)
    : _files(files), _fileCount(fileCount) { }

SdFolder::~SdFolder()
{
    for (int i = 0; i < _fileCount; i++)
        delete _files[i];
    free(_files);
}

std::unique_ptr<const FileInfo*[]> SdFolder::FilterAndSort(
    const SdFolderFilterSortParams& filterSortParams, u32& resultCount) const
{
    auto sortedFilteredFiles = std::make_unique<const FileInfo*[]>(_fileCount);
    u32 filteredCount = 0;
    const bool hasQuery = filterSortParams.searchQuery && filterSortParams.searchQuery[0] != 0;

    for (int i = 0; i < _fileCount; i++)
    {
        const FileInfo* file = _files[i];
        const char* fileName = file->GetFileName();
        bool isHidden = isJunkEntryName(fileName) || file->IsHidden() || isUserHidden(file, filterSortParams);
        auto classification = file->GetFileType()->GetClassification();
        if (classification == FileTypeClassification::Unknown)
            continue;
        if (isHidden && !filterSortParams.includeHiddenFiles)
            continue;
        if (hasQuery && !containsCaseInsensitive(fileName, filterSortParams.searchQuery))
            continue;

        sortedFilteredFiles[filteredCount++] = file;
    }

    if (!filterSortParams.preserveOrder)
    {
        if (filterSortParams.sortType == SdFolderSortType::MostPlayed)
        {
            struct SortEntry
            {
                const FileInfo* file;
                u16 plays;
            };
            auto entries = std::make_unique_for_overwrite<SortEntry[]>(filteredCount);
            for (u32 i = 0; i < filteredCount; ++i)
            {
                entries[i].file = sortedFilteredFiles[i];
                entries[i].plays = getPlayCount(sortedFilteredFiles[i], filterSortParams);
            }
            std::sort(entries.get(), entries.get() + filteredCount,
                [] (const SortEntry& a, const SortEntry& b)
                {
                    bool result = true;
                    if (CompareClassification(a.file, b.file, result))
                        return result;
                    if (a.file->GetFileType()->GetClassification() == FileTypeClassification::Folder &&
                        b.file->GetFileType()->GetClassification() == FileTypeClassification::Folder)
                    {
                        return CompareName(a.file, b.file);
                    }
                    if (a.plays != b.plays)
                        return a.plays > b.plays;
                    return CompareName(a.file, b.file);
                });
            for (u32 i = 0; i < filteredCount; ++i)
            {
                sortedFilteredFiles[i] = entries[i].file;
            }
        }
        else
        {
            std::sort(sortedFilteredFiles.get(), sortedFilteredFiles.get() + filteredCount,
                [&filterSortParams] (const FileInfo*& a, const FileInfo*& b)
                {
                    bool result = true;
                    if (CompareClassification(a, b, result))
                        return result;

                    auto sortType = filterSortParams.sortType;
                    auto sortDirection = filterSortParams.sortDirection;
                    if (a->GetFileType()->GetClassification() == FileTypeClassification::Folder &&
                        b->GetFileType()->GetClassification() == FileTypeClassification::Folder)
                    {
                        sortType = SdFolderSortType::Name;
                        sortDirection = SdFolderSortDirection::Ascending;
                    }
                    switch (sortType)
                    {
                        case SdFolderSortType::LastModified:
                        {
                            u32 aStamp = a->GetModifiedStamp();
                            u32 bStamp = b->GetModifiedStamp();
                            if (aStamp != bStamp)
                            {
                                result = sortDirection == SdFolderSortDirection::Ascending
                                    ? (aStamp < bStamp)
                                    : (aStamp > bStamp);
                                return result;
                            }
                            return sortDirection == SdFolderSortDirection::Ascending
                                ? CompareName(a, b)
                                : CompareName(b, a);
                        }
                        case SdFolderSortType::Name:
                        default:
                        {
                            return sortDirection == SdFolderSortDirection::Ascending
                                ? CompareName(a, b)
                                : CompareName(b, a);
                        }
                    }
                });
        }
    }
    resultCount = filteredCount;
    return sortedFilteredFiles;
}

bool SdFolder::CompareClassification(const FileInfo* a, const FileInfo* b, bool& result)
{
    auto aClassification = a->GetFileType()->GetClassification();
    auto bClassification = b->GetFileType()->GetClassification();
    if (aClassification == bClassification)
        return false;

    if (aClassification == FileTypeClassification::Folder)
    {
        result = true;
        return true;
    }
    else if (bClassification == FileTypeClassification::Folder)
    {
        result = false;
        return true;
    }

    return false;
}

bool SdFolder::CompareName(const FileInfo* a, const FileInfo* b)
{
    return strcasecmp(a->GetFileName(), b->GetFileName()) < 0;
}

void SdFolder::SortByNameInPlace()
{
    std::sort(_files, _files + _fileCount, CompareName);
}

const FileInfo* SdFolder::BinarySearch(const char* fileName) const
{
    if (_fileCount != 0)
    {
        const auto file = std::lower_bound(_files, _files + _fileCount, fileName,
            [] (const FileInfo* entry, const char* value)
            {
                return strcasecmp(entry->GetFileName(), value) < 0;
            });

        if (file != _files + _fileCount && !strcasecmp((*file)->GetFileName(), fileName))
        {
            return *file;
        }
    }

    return nullptr;
}
