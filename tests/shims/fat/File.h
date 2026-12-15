#pragma once
#include "ff.h"
#include "FastFileRef.h"

class File
{
    FIL _file{};

public:
    File() = default;
    ~File() { Close(); }

    FRESULT Open(const TCHAR* path, BYTE mode);
    void Open(const FastFileRef& fastFileRef, BYTE mode);
    FRESULT Close();
    FRESULT Read(void* buff, u32 count, u32& bytesRead);
    bool ReadExact(void* buff, u32 count);
    FRESULT Write(const void* buff, u32 count, u32& bytesWritten);
    FRESULT Seek(FSIZE_t offset);
    FRESULT Truncate();
    FRESULT Sync();
    bool IsEof();
    FSIZE_t GetOffset();
    FSIZE_t GetSize();
    FRESULT Rewind();
};
