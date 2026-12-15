#pragma once
#include "ff.h"

class Directory
{
    DIR _directory{};

public:
    Directory() = default;
    ~Directory() { Close(); }

    FRESULT Open(const TCHAR* path);
    FRESULT Close();
    FRESULT Read(FILINFO* fileInfo);
    FRESULT Rewind();

    DIR* GetFatFsDirectory() { return &_directory; }
};
