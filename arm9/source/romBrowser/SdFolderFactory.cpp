#include "common.h"
#include <string.h>
#include <vector>
#include "fat/Directory.h"
#include "core/StringUtil.h"
#include "FileInfo.h"
#include "FileType/Folder/FolderFileType.h"
#include "SdFolderFactory.h"

std::unique_ptr<SdFolder> SdFolderFactory::CreateFromPath(const char* path) const
{
    Directory directory;
    if (directory.Open(path) != FR_OK)
        return nullptr;

    int count = 0;
    int bufferSize = 8;
    auto fileInfos = (FileInfo**)malloc(sizeof(FileInfo*) * bufferSize);
    if (!fileInfos)
        return nullptr;
    auto sdFileInfo = std::make_unique<FILINFO>();
    while (true)
    {
        if (directory.Read(sdFileInfo.get()) != FR_OK)
        {
            for (int i = 0; i < count; i++)
                delete fileInfos[i];
            free(fileInfos);
            return nullptr;
        }

        if (sdFileInfo->fname[0] == 0)
            break;

        if (count >= bufferSize)
        {
            bufferSize *= 2;
            auto grown = (FileInfo**)realloc(fileInfos, sizeof(FileInfo*) * bufferSize);
            if (!grown)
                break;
            fileInfos = grown;
        }
        auto fileType = sdFileInfo->fattrib & AM_DIR
            ? &FolderFileType::sInstance
            : _fileTypeProvider->GetFileType(sdFileInfo->fname);
        fileInfos[count++] = new FileInfo(sdFileInfo->fname, fileType,
            FastFileRef(directory.GetFatFsDirectory(), sdFileInfo.get()), sdFileInfo->fattrib,
            nullptr, sdFileInfo->fdate, sdFileInfo->ftime);
    }

    return std::make_unique<SdFolder>(fileInfos, count);
}

std::unique_ptr<SdFolder> SdFolderFactory::CreateFromPathList(const std::vector<String<char, 256>>& paths) const
{
    int count = 0;
    int bufferSize = std::max(8, (int)paths.size());
    auto fileInfos = (FileInfo**)malloc(sizeof(FileInfo*) * bufferSize);
    if (!fileInfos)
        return nullptr;
    auto sdFileInfo = std::make_unique<FILINFO>();

    for (const auto& entry : paths)
    {
        const char* fullPath = entry.GetString();
        if (!fullPath || fullPath[0] == 0)
            continue;

        const char* lastSlash = strrchr(fullPath, '/');
        if (!lastSlash || lastSlash[1] == 0)
            continue;

        char dirPath[256];
        if (lastSlash == fullPath)
        {
            StringUtil::Copy(dirPath, "/", sizeof(dirPath));
        }
        else
        {
            u32 dirLen = std::min((u32)(lastSlash - fullPath), (u32)(sizeof(dirPath) - 1));
            memcpy(dirPath, fullPath, dirLen);
            dirPath[dirLen] = 0;
        }
        const char* fileName = lastSlash + 1;

        Directory directory;
        if (directory.Open(dirPath) != FR_OK)
            continue;

        while (directory.Read(sdFileInfo.get()) == FR_OK && sdFileInfo->fname[0] != 0)
        {
            if (sdFileInfo->fattrib & AM_DIR)
                continue;

            if (strcasecmp(sdFileInfo->fname, fileName) == 0)
            {
                if (count >= bufferSize)
                {
                    bufferSize *= 2;
                    auto grown = (FileInfo**)realloc(fileInfos, sizeof(FileInfo*) * bufferSize);
                    if (!grown)
                        break;
                    fileInfos = grown;
                }
                auto fileType = _fileTypeProvider->GetFileType(sdFileInfo->fname);
                fileInfos[count++] = new FileInfo(sdFileInfo->fname, fileType,
                    FastFileRef(directory.GetFatFsDirectory(), sdFileInfo.get()),
                    sdFileInfo->fattrib, fullPath, sdFileInfo->fdate, sdFileInfo->ftime);
                break;
            }
        }
    }

    return std::make_unique<SdFolder>(fileInfos, count);
}