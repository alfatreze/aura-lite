#pragma once
#include <stdint.h>
#include <stddef.h>
#include <nds/ndstypes.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef unsigned int UINT;
typedef unsigned char BYTE;
typedef uint16_t WORD;
typedef uint16_t WCHAR;
typedef uint32_t DWORD;
typedef uint64_t QWORD;
typedef DWORD FSIZE_t;
typedef char TCHAR;

typedef enum
{
    FR_OK = 0,
    FR_DISK_ERR,
    FR_INT_ERR,
    FR_NOT_READY,
    FR_NO_FILE,
    FR_NO_PATH,
    FR_INVALID_NAME,
    FR_DENIED,
    FR_EXIST,
    FR_INVALID_OBJECT,
    FR_WRITE_PROTECTED,
    FR_INVALID_DRIVE,
    FR_NOT_ENABLED,
    FR_NO_FILESYSTEM,
    FR_MKFS_ABORTED,
    FR_TIMEOUT,
    FR_LOCKED,
    FR_NOT_ENOUGH_CORE,
    FR_TOO_MANY_OPEN_FILES,
    FR_INVALID_PARAMETER
} FRESULT;

#define FA_READ             0x01
#define FA_WRITE            0x02
#define FA_OPEN_EXISTING    0x00
#define FA_CREATE_NEW       0x04
#define FA_CREATE_ALWAYS    0x08
#define FA_OPEN_ALWAYS      0x10
#define FA_OPEN_APPEND      0x30

#define AM_RDO  0x01
#define AM_HID  0x02
#define AM_SYS  0x04
#define AM_DIR  0x10
#define AM_ARC  0x20

typedef struct FATFS
{
    WORD id;
    BYTE win[512];
} FATFS;

typedef struct
{
    FATFS* fs;
    WORD id;
    BYTE attr;
    DWORD sclust;
    FSIZE_t objsize;
} FFOBJID;

typedef struct
{
    FFOBJID obj;
    BYTE flag;
    BYTE err;
    FSIZE_t fptr;
    DWORD sect;
    DWORD dir_sect;
    BYTE* dir_ptr;
    void* _hostFp;
    char _dsPath[256];
    bool _corruptRead;
} FIL;

typedef struct
{
    FFOBJID obj;
    void* _hostDir;
    char _dirPath[512];
} DIR;

typedef struct
{
    FSIZE_t fsize;
    WORD fdate;
    WORD ftime;
    BYTE fattrib;
    TCHAR fname[256];
    DWORD fdirsect;
    DWORD fdiroffs;
    DWORD fclust;
    char _hostFullPath[512];
} FILINFO;

FRESULT f_stat(const TCHAR* path, FILINFO* fno);
FRESULT f_mkdir(const TCHAR* path);
FRESULT f_unlink(const TCHAR* path);
FRESULT f_rename(const TCHAR* path_old, const TCHAR* path_new);
FRESULT f_chdir(const TCHAR* path);
FRESULT f_getcwd(TCHAR* buff, UINT len);

#ifdef __cplusplus
}
#endif
