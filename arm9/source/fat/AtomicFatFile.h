#pragma once

#include <nds/ndstypes.h>
#include <stddef.h>

using FatFileValidator = bool (*)(const char* path, void* ctx);

namespace AtomicFatFile
{
    enum class FatProbeStatus : u8
    {
        Absent = 0,
        Regular,
        Error
    };

    enum class RecoverStatus : u8
    {
        Clean = 0,
        RestoredBak,
        PromotedPart,
        BlockedCorrupt
    };

    enum class PrevGenAllocStatus : u8
    {
        Allocated = 0,
        PathTooLong,
        IoError
    };

    FatProbeStatus ProbeFile(const char* path);
    PrevGenAllocStatus AllocateNextPrevGenerationPath(
        const char* basePath,
        char* outPrevPath,
        size_t outSize);

    void EnsureParentDirectories(const char* filePath);

    u64 ComputeBufferFnv1a64(const void* data, u32 len);
    bool ComputeFileSizeAndFnv1a64(const char* path, u32& outSize, u64& outHash);
    bool ValidateFileSizeAndFnv1a64(const char* path, u32 expectedSize, u64 expectedHash);

    RecoverStatus RecoverValidatedStatus(const char* dstPath, FatFileValidator validator, void* ctx = nullptr);
    bool RecoverValidated(const char* dstPath, FatFileValidator validator, void* ctx = nullptr);

    bool CommitValidatedPartWithBackup(
        const char* partPath,
        const char* dstPath,
        FatFileValidator validator,
        void* ctx = nullptr,
        FatFileValidator genValidator = nullptr,
        void* genCtx = nullptr);

    bool WriteValidated(
        const char* dstPath,
        const void* data,
        u32 len,
        FatFileValidator extraValidator = nullptr,
        void* extraCtx = nullptr);

    bool CopyAndVerify(const char* srcPath, const char* dstPath);
}
