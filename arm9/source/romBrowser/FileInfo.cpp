#include "common.h"
#include <string.h>
#include "core/StringUtil.h"
#include "FileInfo.h"

FileInfo::FileInfo(const FileInfo& fileInfo)
    : _type(fileInfo._type), _fastFileRef(fileInfo._fastFileRef), _attributes(fileInfo._attributes)
    , _modifiedDate(fileInfo._modifiedDate), _modifiedTime(fileInfo._modifiedTime)
{
    const char* srcName = fileInfo.GetFileName();
    if (srcName)
    {
        u32 bufferLength = strlen(srcName) + 1;
        _name = std::make_unique_for_overwrite<TCHAR[]>(bufferLength);
        StringUtil::Copy(_name.get(), srcName, bufferLength);
    }
    if (fileInfo._fullPath)
    {
        u32 fullLen = strlen(fileInfo._fullPath.get()) + 1;
        _fullPath = std::make_unique_for_overwrite<TCHAR[]>(fullLen);
        StringUtil::Copy(_fullPath.get(), fileInfo._fullPath.get(), fullLen);
    }
}

FileInfo::FileInfo(const TCHAR* fileName, const FileType* type, const FastFileRef& fastFileRef, u8 attributes,
    const TCHAR* fullPath, u16 fdate, u16 ftime)
    : _type(type), _fastFileRef(fastFileRef), _attributes(attributes)
    , _modifiedDate(fdate), _modifiedTime(ftime)
{
    const char* safeName = fileName ? fileName : "";
    u32 bufferLength = strlen(safeName) + 1;
    _name = std::make_unique_for_overwrite<TCHAR[]>(bufferLength);
    StringUtil::Copy(_name.get(), safeName, bufferLength);
    if (fullPath && fullPath[0] != 0)
    {
        u32 fullLen = strlen(fullPath) + 1;
        _fullPath = std::make_unique_for_overwrite<TCHAR[]>(fullLen);
        StringUtil::Copy(_fullPath.get(), fullPath, fullLen);
    }
}
