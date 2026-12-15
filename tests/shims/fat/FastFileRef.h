#pragma once
#include "ff.h"
#include <string.h>

class FastFileRef
{
    FATFS* _fatFs = nullptr;
    u32 _dirSector = 0;
    u32 _dirSectorOffset = 0;
    u32 _startCluster = 0;
    FSIZE_t _fileSize = 0;
    char _hostFullPath[512] = { 0 };

public:
    FastFileRef() { }

    explicit FastFileRef(const DIR* directory, const FILINFO* fileInfo)
        : _fatFs(directory ? directory->obj.fs : nullptr)
        , _dirSector(fileInfo ? fileInfo->fdirsect : 0)
        , _dirSectorOffset(fileInfo ? fileInfo->fdiroffs : 0)
        , _startCluster(fileInfo ? fileInfo->fclust : 0)
        , _fileSize(fileInfo ? fileInfo->fsize : 0)
    {
        if (fileInfo)
        {
            strncpy(_hostFullPath, fileInfo->_hostFullPath, sizeof(_hostFullPath) - 1);
            _hostFullPath[sizeof(_hostFullPath) - 1] = 0;
        }
    }

    FATFS* GetFatFs() const { return _fatFs; }
    u32 GetDirSector() const { return _dirSector; }
    u32 GetDirSectorOffset() const { return _dirSectorOffset; }
    u32 GetStartCluster() const { return _startCluster; }
    FSIZE_t GetFileSize() const { return _fileSize; }
    const char* GetHostFullPath() const { return _hostFullPath; }
};
