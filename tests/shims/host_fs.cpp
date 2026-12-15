#include "host_fs.h"
#include "fat/File.h"
#include "fat/Directory.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <mutex>

extern "C" {
    void* host_posix_opendir(const char* path);
    int host_posix_readdir(void* handle, char* outName, unsigned int maxLen);
    void host_posix_closedir(void* handle);
    void host_posix_rewinddir(void* handle);
}

static FATFS sHostFatFs{};
FATFS gFatFs{};

namespace
{
    std::mutex sFsMutex;
    std::string sRoot = "/tmp/sakura_host_fs";
    std::string sCwd = "/";
    HostFs::FaultConfig sFaults{};

    bool matchesFilter(const char* path, const char* substr)
    {
        return path && substr && substr[0] != '\0' && strstr(path, substr) != nullptr;
    }

    bool matchesExactPath(const char* path, const char* exact)
    {
        return path && exact && exact[0] != '\0' && strcmp(path, exact) == 0;
    }

    std::string normalizeDsPath(const char* dsPath)
    {
        if (!dsPath || dsPath[0] == 0)
            return sCwd;
        std::string p(dsPath);
        if (p.rfind("fat:", 0) == 0)
            p = p.substr(4);
        if (p == ".")
            return sCwd;
        if (p[0] != '/')
        {
            if (sCwd == "/")
                p = "/" + p;
            else
                p = sCwd + "/" + p;
        }
        return p;
    }

    WORD packFatDate(time_t t)
    {
        struct tm tmVal{};
        localtime_r(&t, &tmVal);
        int year = tmVal.tm_year - 80;
        if (year < 0) year = 0;
        if (year > 127) year = 127;
        return static_cast<WORD>((year << 9) | ((tmVal.tm_mon + 1) << 5) | tmVal.tm_mday);
    }

    WORD packFatTime(time_t t)
    {
        struct tm tmVal{};
        localtime_r(&t, &tmVal);
        return static_cast<WORD>((tmVal.tm_hour << 11) | (tmVal.tm_min << 5) | (tmVal.tm_sec / 2));
    }

    FRESULT errnoToFresult(int err)
    {
        switch (err)
        {
            case ENOENT: return FR_NO_FILE;
            case ENOTDIR: return FR_NO_PATH;
            case EACCES:
            case EROFS:
            case EPERM: return FR_DENIED;
            case EEXIST: return FR_EXIST;
            default: return FR_DISK_ERR;
        }
    }
}

namespace HostFs
{
    void SetRoot(const std::string& rootPath)
    {
        std::lock_guard<std::mutex> lock(sFsMutex);
        sRoot = rootPath;
        sCwd = "/";
    }

    const std::string& GetRoot()
    {
        return sRoot;
    }

    std::string ResolvePath(const char* dsPath)
    {
        std::lock_guard<std::mutex> lock(sFsMutex);
        std::string norm = normalizeDsPath(dsPath);
        if (norm == "/")
            return sRoot;
        return sRoot + norm;
    }

    const std::string& GetCwd()
    {
        return sCwd;
    }

    void SetCwd(const std::string& dsPath)
    {
        std::lock_guard<std::mutex> lock(sFsMutex);
        sCwd = dsPath.empty() ? "/" : dsPath;
    }

    void ResetFaults()
    {
        std::lock_guard<std::mutex> lock(sFsMutex);
        sFaults = FaultConfig{};
    }

    FaultConfig& MutableFaults()
    {
        return sFaults;
    }
}

static std::string resolvePathLocked(const char* dsPath)
{
    std::string norm = normalizeDsPath(dsPath);
    if (norm == "/")
        return sRoot;
    return sRoot + norm;
}

FRESULT File::Open(const TCHAR* path, BYTE mode)
{
    Close();
    if (!path || path[0] == 0)
        return FR_INVALID_NAME;

    std::lock_guard<std::mutex> lock(sFsMutex);
    std::string hostPath = resolvePathLocked(path);

    const char* fopenMode = "rb";
    bool createAlways = (mode & FA_CREATE_ALWAYS) != 0;
    bool createNew = (mode & FA_CREATE_NEW) != 0;
    bool openAlways = (mode & FA_OPEN_ALWAYS) != 0;
    bool wantWrite = (mode & FA_WRITE) != 0;
    bool wantRead = (mode & FA_READ) != 0;

    if (createNew)
    {
        struct stat st{};
        if (stat(hostPath.c_str(), &st) == 0)
            return FR_EXIST;
        fopenMode = wantRead ? "w+b" : "wb";
    }
    else if (createAlways)
    {
        fopenMode = wantRead ? "w+b" : "wb";
    }
    else if (openAlways)
    {
        struct stat st{};
        if (stat(hostPath.c_str(), &st) == 0)
            fopenMode = wantWrite ? "r+b" : "rb";
        else
            fopenMode = wantRead ? "w+b" : "wb";
    }
    else if (wantWrite)
    {
        fopenMode = "r+b";
    }
    else
    {
        fopenMode = "rb";
    }

    FILE* fp = fopen(hostPath.c_str(), fopenMode);
    if (!fp)
        return errnoToFresult(errno);

    _file._hostFp = fp;
    _file.flag = mode;
    _file.err = 0;
    _file.fptr = 0;
    strncpy(_file._dsPath, path, sizeof(_file._dsPath) - 1);
    _file._dsPath[sizeof(_file._dsPath) - 1] = '\0';
    _file._corruptRead = wantRead && !wantWrite && matchesExactPath(path, sFaults.corruptReadExactPath);
    fseek(fp, 0, SEEK_END);
    _file.obj.objsize = static_cast<FSIZE_t>(ftell(fp));
    fseek(fp, 0, SEEK_SET);
    return FR_OK;
}

void File::Open(const FastFileRef& fastFileRef, BYTE mode)
{
    Close();
    const char* p = fastFileRef.GetHostFullPath();
    if (!p || p[0] == 0)
        return;

    FILE* fp = fopen(p, (mode & FA_WRITE) ? "r+b" : "rb");
    if (!fp)
        return;

    _file._hostFp = fp;
    _file.flag = mode;
    _file.err = 0;
    _file.fptr = 0;
    fseek(fp, 0, SEEK_END);
    _file.obj.objsize = static_cast<FSIZE_t>(ftell(fp));
    fseek(fp, 0, SEEK_SET);
}

FRESULT File::Close()
{
    if (_file._hostFp)
    {
        fclose(static_cast<FILE*>(_file._hostFp));
        _file._hostFp = nullptr;
    }
    _file._dsPath[0] = '\0';
    _file._corruptRead = false;
    return FR_OK;
}

FRESULT File::Read(void* buff, u32 count, u32& bytesRead)
{
    bytesRead = 0;
    if (!_file._hostFp)
        return FR_INVALID_OBJECT;
    if (matchesFilter(_file._dsPath, sFaults.failReadContains))
    {
        if (sFaults.failReadRemaining < 0)
            return sFaults.readError;
        if (sFaults.failReadRemaining > 0)
        {
            --sFaults.failReadRemaining;
            return sFaults.readError;
        }
    }
    size_t n = fread(buff, 1, count, static_cast<FILE*>(_file._hostFp));
    bytesRead = static_cast<u32>(n);
    _file.fptr += bytesRead;
    if (_file._corruptRead && bytesRead > 0 && buff)
        static_cast<u8*>(buff)[0] ^= 0x5Au;
    if (ferror(static_cast<FILE*>(_file._hostFp)))
        return FR_DISK_ERR;
    return FR_OK;
}

bool File::ReadExact(void* buff, u32 count)
{
    u32 bytesRead = 0;
    return Read(buff, count, bytesRead) == FR_OK && bytesRead == count;
}

FRESULT File::Write(const void* buff, u32 count, u32& bytesWritten)
{
    bytesWritten = 0;
    if (!_file._hostFp)
        return FR_INVALID_OBJECT;
    if (matchesFilter(_file._dsPath, sFaults.failWriteContains))
        return sFaults.writeError;
    size_t n = fwrite(buff, 1, count, static_cast<FILE*>(_file._hostFp));
    bytesWritten = static_cast<u32>(n);
    _file.fptr += bytesWritten;
    if (_file.fptr > _file.obj.objsize)
        _file.obj.objsize = _file.fptr;
    if (n < count || ferror(static_cast<FILE*>(_file._hostFp)))
        return FR_DISK_ERR;
    return FR_OK;
}

FRESULT File::Seek(FSIZE_t offset)
{
    if (!_file._hostFp)
        return FR_INVALID_OBJECT;
    if (fseek(static_cast<FILE*>(_file._hostFp), static_cast<long>(offset), SEEK_SET) != 0)
        return FR_DISK_ERR;
    _file.fptr = offset;
    return FR_OK;
}

FRESULT File::Truncate()
{
    if (!_file._hostFp)
        return FR_INVALID_OBJECT;
    fflush(static_cast<FILE*>(_file._hostFp));
    if (ftruncate(fileno(static_cast<FILE*>(_file._hostFp)), static_cast<off_t>(_file.fptr)) != 0)
        return FR_DISK_ERR;
    _file.obj.objsize = _file.fptr;
    return FR_OK;
}

FRESULT File::Sync()
{
    if (!_file._hostFp)
        return FR_INVALID_OBJECT;
    if (matchesFilter(_file._dsPath, sFaults.failSyncContains))
        return sFaults.syncError;
    return fflush(static_cast<FILE*>(_file._hostFp)) == 0 ? FR_OK : FR_DISK_ERR;
}

bool File::IsEof()
{
    if (!_file._hostFp)
        return true;
    return _file.fptr >= _file.obj.objsize;
}

FSIZE_t File::GetOffset()
{
    return _file.fptr;
}

FSIZE_t File::GetSize()
{
    if (!_file._hostFp)
        return 0;
    FILE* fp = static_cast<FILE*>(_file._hostFp);
    long cur = ftell(fp);
    fseek(fp, 0, SEEK_END);
    long end = ftell(fp);
    fseek(fp, cur, SEEK_SET);
    _file.obj.objsize = static_cast<FSIZE_t>(end);
    return _file.obj.objsize;
}

FRESULT File::Rewind()
{
    return Seek(0);
}

FRESULT Directory::Open(const TCHAR* path)
{
    Close();
    if (!path || path[0] == 0)
        return FR_INVALID_NAME;

    std::lock_guard<std::mutex> lock(sFsMutex);
    std::string hostPath = resolvePathLocked(path);
    void* d = host_posix_opendir(hostPath.c_str());
    if (!d)
        return errnoToFresult(errno);

    _directory._hostDir = d;
    _directory.obj.fs = &sHostFatFs;
    strncpy(_directory._dirPath, hostPath.c_str(), sizeof(_directory._dirPath) - 1);
    _directory._dirPath[sizeof(_directory._dirPath) - 1] = 0;
    return FR_OK;
}

FRESULT Directory::Close()
{
    if (_directory._hostDir)
    {
        host_posix_closedir(_directory._hostDir);
        _directory._hostDir = nullptr;
    }
    return FR_OK;
}

FRESULT Directory::Read(FILINFO* fileInfo)
{
    if (!fileInfo)
        return FR_INVALID_PARAMETER;
    memset(fileInfo, 0, sizeof(FILINFO));
    if (!_directory._hostDir)
        return FR_INVALID_OBJECT;

    if (!host_posix_readdir(_directory._hostDir, fileInfo->fname, sizeof(fileInfo->fname)))
        return FR_OK; // fname[0] == 0 indicates end of directory

    std::string full = std::string(_directory._dirPath) + "/" + fileInfo->fname;
    strncpy(fileInfo->_hostFullPath, full.c_str(), sizeof(fileInfo->_hostFullPath) - 1);

    struct stat st{};
    if (stat(full.c_str(), &st) == 0)
    {
        fileInfo->fsize = static_cast<FSIZE_t>(st.st_size);
        fileInfo->fattrib = S_ISDIR(st.st_mode) ? AM_DIR : AM_ARC;
        fileInfo->fdate = packFatDate(st.st_mtime);
        fileInfo->ftime = packFatTime(st.st_mtime);
        fileInfo->fclust = static_cast<DWORD>(st.st_ino & 0xFFFFFFFFu);
    }
    return FR_OK;
}

FRESULT Directory::Rewind()
{
    if (!_directory._hostDir)
        return FR_INVALID_OBJECT;
    host_posix_rewinddir(_directory._hostDir);
    return FR_OK;
}

extern "C" {

FRESULT f_stat(const TCHAR* path, FILINFO* fno)
{
    std::lock_guard<std::mutex> lock(sFsMutex);
    if (matchesFilter(path, sFaults.failStatContains))
    {
        if (sFaults.failStatRemaining < 0)
            return sFaults.statError;
        if (sFaults.failStatRemaining > 0)
        {
            --sFaults.failStatRemaining;
            return sFaults.statError;
        }
    }
    std::string hostPath = resolvePathLocked(path);
    struct stat st{};
    if (stat(hostPath.c_str(), &st) != 0)
        return errnoToFresult(errno);
    if (fno)
    {
        memset(fno, 0, sizeof(FILINFO));
        fno->fsize = static_cast<FSIZE_t>(st.st_size);
        fno->fattrib = S_ISDIR(st.st_mode) ? AM_DIR : AM_ARC;
        fno->fdate = packFatDate(st.st_mtime);
        fno->ftime = packFatTime(st.st_mtime);
    }
    return FR_OK;
}

FRESULT f_mkdir(const TCHAR* path)
{
    std::lock_guard<std::mutex> lock(sFsMutex);
    std::string hostPath = resolvePathLocked(path);
    if (mkdir(hostPath.c_str(), 0755) != 0)
        return errnoToFresult(errno);
    return FR_OK;
}

FRESULT f_unlink(const TCHAR* path)
{
    std::lock_guard<std::mutex> lock(sFsMutex);
    if (matchesFilter(path, sFaults.failUnlinkContains))
        return sFaults.unlinkError;
    std::string hostPath = resolvePathLocked(path);
    if (unlink(hostPath.c_str()) != 0)
    {
        if (rmdir(hostPath.c_str()) != 0)
            return errnoToFresult(errno);
    }
    return FR_OK;
}

FRESULT f_rename(const TCHAR* path_old, const TCHAR* path_new)
{
    std::lock_guard<std::mutex> lock(sFsMutex);
    if (matchesFilter(path_old, sFaults.failRenameContains) ||
        matchesFilter(path_new, sFaults.failRenameContains))
    {
        return sFaults.renameError;
    }
    std::string oldHost = resolvePathLocked(path_old);
    std::string newHost = resolvePathLocked(path_new);
    if (rename(oldHost.c_str(), newHost.c_str()) != 0)
        return errnoToFresult(errno);
    return FR_OK;
}

FRESULT f_chdir(const TCHAR* path)
{
    std::lock_guard<std::mutex> lock(sFsMutex);
    std::string norm = normalizeDsPath(path);
    std::string hostPath = (norm == "/") ? sRoot : (sRoot + norm);
    struct stat st{};
    if (stat(hostPath.c_str(), &st) != 0 || !S_ISDIR(st.st_mode))
        return FR_NO_PATH;
    sCwd = norm;
    return FR_OK;
}

FRESULT f_getcwd(TCHAR* buff, UINT len)
{
    std::lock_guard<std::mutex> lock(sFsMutex);
    if (!buff || len == 0)
        return FR_INVALID_PARAMETER;
    strncpy(buff, sCwd.c_str(), len - 1);
    buff[len - 1] = 0;
    return FR_OK;
}

}
