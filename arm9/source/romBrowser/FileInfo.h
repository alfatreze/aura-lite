#pragma once
#include "fat/ff.h"
#include "fat/FastFileRef.h"
#include "FileType/FileType.h"

class InternalFileInfo;

class FileInfo
{
public:
    FileInfo() = default;
    FileInfo(const FileInfo& fileInfo);
    FileInfo(FileInfo&&) noexcept = default;
    FileInfo(const TCHAR* fileName, const FileType* type, const FastFileRef& fastFileRef, u8 attributes,
        const TCHAR* fullPath = nullptr, u16 fdate = 0, u16 ftime = 0);

    FileInfo& operator=(const FileInfo&) = delete;
    FileInfo& operator=(FileInfo&& rhs) noexcept
    {
        if (this != &rhs)
        {
            _name = std::move(rhs._name);
            _fullPath = std::move(rhs._fullPath);
            _type = rhs._type;
            _fastFileRef = rhs._fastFileRef;
            _attributes = rhs._attributes;
            _modifiedDate = rhs._modifiedDate;
            _modifiedTime = rhs._modifiedTime;
        }

        return *this;
    }

    const TCHAR* GetFileName() const { return _name ? _name.get() : ""; }
    const TCHAR* GetFullPath() const { return _fullPath.get(); }
    const FileType* GetFileType() const { return _type; }
    u32 GetFileSize() const { return _fastFileRef.GetFileSize(); }
    u32 GetModifiedStamp() const { return (static_cast<u32>(_modifiedDate) << 16) | _modifiedTime; }

    InternalFileInfo* CreateInternalFileInfo() const
    {
        return _type->CreateInternalFileInfo(_fastFileRef);
    }

    const FastFileRef& GetFastFileRef() const { return _fastFileRef; }

    bool IsReadOnly() const { return _attributes & AM_RDO; }
    bool IsHidden() const { return _attributes & AM_HID; }
    bool IsSystem() const { return _attributes & AM_SYS; }

private:
    std::unique_ptr<TCHAR[]> _name;
    std::unique_ptr<TCHAR[]> _fullPath;
    const FileType* _type = nullptr;
    FastFileRef _fastFileRef{};
    u8 _attributes = 0;
    u16 _modifiedDate = 0;
    u16 _modifiedTime = 0;
};
