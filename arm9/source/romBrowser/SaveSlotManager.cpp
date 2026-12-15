#include "common.h"
#include <memory>
#include <string.h>
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "fat/ff.h"
#include "fat/File.h"
#include "SaveSlotManager.h"

namespace
{
    void extractStem(const char* fileName, char* outStem, u32 maxLen)
    {
        StringUtil::Copy(outStem, fileName, maxLen);
        char* dot = strrchr(outStem, '.');
        if (dot && dot > outStem)
            *dot = 0;
    }
}

void SaveSlotManager::BuildSavePathForRom(const char* romPath, u8 saveSlot, char* outPath, u32 maxLen)
{
    StringUtil::Copy(outPath, romPath, maxLen);
    char* lastSlash = strrchr(outPath, '/');
    char* lastDot = strrchr(lastSlash ? lastSlash + 1 : outPath, '.');
    if (lastDot)
        *lastDot = 0;

    char ext[8];
    if (saveSlot > 0 && saveSlot <= 3)
        mini_snprintf(ext, sizeof(ext), ".sav%u", saveSlot);
    else
        StringUtil::Copy(ext, ".sav", sizeof(ext));

    strlcat(outPath, ext, maxLen);
}

bool SaveSlotManager::BackupSave(const char* romPath, const char* fileName, u8 saveSlot,
    char* outStatus, u32 maxLen)
{
    char srcSavePath[256];
    BuildSavePathForRom(romPath, saveSlot, srcSavePath, sizeof(srcSavePath));

    auto srcFile = std::make_unique<File>();
    if (srcFile->Open(srcSavePath, FA_READ | FA_OPEN_EXISTING) != FR_OK)
    {
        StringUtil::Copy(outStatus, "No .sav found", maxLen);
        return false;
    }

    f_mkdir("/_pico");
    f_mkdir("/_pico/backups");

    char stem[160];
    extractStem(fileName, stem, sizeof(stem));

    char dstPath[256];
    if (saveSlot > 0)
        mini_snprintf(dstPath, sizeof(dstPath), "/_pico/backups/%s_s%u.sav", stem, saveSlot);
    else
        mini_snprintf(dstPath, sizeof(dstPath), "/_pico/backups/%s.sav", stem);

    auto dstFile = std::make_unique<File>();
    if (dstFile->Open(dstPath, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
    {
        StringUtil::Copy(outStatus, "Backup write err", maxLen);
        return false;
    }

    constexpr u32 CHUNK_SIZE = 4096;
    auto buffer = std::make_unique_for_overwrite<u8[]>(CHUNK_SIZE);
    u32 remaining = srcFile->GetSize();
    bool ok = true;
    while (remaining > 0)
    {
        u32 toRead = remaining < CHUNK_SIZE ? remaining : CHUNK_SIZE;
        u32 readBytes = 0;
        u32 writtenBytes = 0;
        if (srcFile->Read(buffer.get(), toRead, readBytes) != FR_OK || readBytes == 0 ||
            dstFile->Write(buffer.get(), readBytes, writtenBytes) != FR_OK || writtenBytes != readBytes)
        {
            ok = false;
            break;
        }
        remaining -= readBytes;
    }
    dstFile->Close();
    srcFile->Close();

    StringUtil::Copy(outStatus, ok ? "Backup saved!" : "Backup failed", maxLen);
    return ok;
}
