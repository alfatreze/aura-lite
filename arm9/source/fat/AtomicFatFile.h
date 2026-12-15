#pragma once

#include <nds/ndstypes.h>
#include <stddef.h>

using FatFileValidator = bool (*)(const char* path, void* ctx);

namespace AtomicFatFile
{
    void EnsureParentDirectories(const char* filePath);

    u64 ComputeBufferFnv1a64(const void* data, u32 len);
    bool ComputeFileSizeAndFnv1a64(const char* path, u32& outSize, u64& outHash);
    bool ValidateFileSizeAndFnv1a64(const char* path, u32 expectedSize, u64 expectedHash);

    bool RecoverValidated(const char* dstPath, FatFileValidator validator, void* ctx = nullptr);

    bool CommitValidatedPartWithBackup(
        const char* partPath,
        const char* dstPath,
        FatFileValidator validator,
        void* ctx = nullptr);

    bool WriteValidated(
        const char* dstPath,
        const void* data,
        u32 len,
        FatFileValidator extraValidator = nullptr,
        void* extraCtx = nullptr);

    bool CopyAndVerify(const char* srcPath, const char* dstPath);
}
