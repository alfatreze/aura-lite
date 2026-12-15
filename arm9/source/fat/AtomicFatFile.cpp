#include "common.h"
#include "AtomicFatFile.h"

#include "core/mini-printf.h"
#include "fat/File.h"
#include "fat/ff.h"

#include <memory>
#include <string.h>

namespace
{
    constexpr u64 kFnv1a64Offset = 14695981039346656037ULL;
    constexpr u64 kFnv1a64Prime = 1099511628211ULL;
    constexpr u32 kIoChunkBytes = 4096u;
    constexpr size_t kPathBufSize = 320;

    u64 updateFnv1a64(u64 hash, const u8* data, u32 len)
    {
        for (u32 i = 0; i < len; ++i)
        {
            hash ^= static_cast<u64>(data[i]);
            hash *= kFnv1a64Prime;
        }
        return hash;
    }

    bool isRegularFile(const char* path)
    {
        return AtomicFatFile::ProbeFile(path) == AtomicFatFile::FatProbeStatus::Regular;
    }

    bool buildSidecarPath(const char* basePath, const char* suffix, char* outPath, size_t outSize)
    {
        if (!basePath || basePath[0] == '\0' || !suffix || !outPath || outSize == 0)
            return false;
        const size_t baseLen = strlen(basePath);
        const size_t sufLen = strlen(suffix);
        if (baseLen + sufLen >= outSize)
            return false;
        int n = mini_snprintf(outPath, static_cast<unsigned int>(outSize), "%s%s", basePath, suffix);
        return n > 0 && static_cast<size_t>(n) == baseLen + sufLen;
    }

    void ensureDirIfMissing(const char* dir)
    {
        if (!dir || dir[0] == '\0')
            return;
        FILINFO st{};
        if (f_stat(dir, &st) != FR_OK)
            f_mkdir(dir);
    }

    struct ExpectedHashContext
    {
        u32 expectedSize;
        u64 expectedHash;
        FatFileValidator extraValidator;
        void* extraCtx;
    };

    bool validateExpectedHashAndExtra(const char* path, void* ctx)
    {
        const auto* info = static_cast<const ExpectedHashContext*>(ctx);
        if (!info)
            return false;
        if (!AtomicFatFile::ValidateFileSizeAndFnv1a64(path, info->expectedSize, info->expectedHash))
            return false;
        if (info->extraValidator && !info->extraValidator(path, info->extraCtx))
            return false;
        return true;
    }

    bool validateNonEmptyFile(const char* path, void*)
    {
        FILINFO st{};
        return isRegularFile(path) && f_stat(path, &st) == FR_OK && st.fsize > 0;
    }
}

namespace AtomicFatFile
{
    FatProbeStatus ProbeFile(const char* path)
    {
        if (!path || path[0] == '\0')
            return FatProbeStatus::Error;
        FILINFO st{};
        const FRESULT fr = f_stat(path, &st);
        if (fr == FR_OK)
            return ((st.fattrib & AM_DIR) == 0) ? FatProbeStatus::Regular : FatProbeStatus::Error;
        if (fr == FR_NO_FILE || fr == FR_NO_PATH)
            return FatProbeStatus::Absent;
        return FatProbeStatus::Error;
    }

    PrevGenAllocStatus AllocateNextPrevGenerationPath(
        const char* basePath,
        char* outPrevPath,
        size_t outSize)
    {
        if (!basePath || basePath[0] == '\0' || !outPrevPath || outSize == 0)
            return PrevGenAllocStatus::PathTooLong;

        for (u32 gen = 1; gen < 100000u; ++gen)
        {
            const int n = mini_snprintf(
                outPrevPath,
                static_cast<unsigned int>(outSize),
                "%s.prev_%u.sav",
                basePath,
                static_cast<unsigned int>(gen));
            if (n <= 0 || static_cast<size_t>(n) >= outSize)
                return PrevGenAllocStatus::PathTooLong;

            const FatProbeStatus probe = ProbeFile(outPrevPath);
            if (probe == FatProbeStatus::Absent)
                return PrevGenAllocStatus::Allocated;
            if (probe == FatProbeStatus::Error)
                return PrevGenAllocStatus::IoError;
        }
        return PrevGenAllocStatus::IoError;
    }

    void EnsureParentDirectories(const char* filePath)
    {
        if (!filePath || filePath[0] == '\0')
            return;

        char buf[kPathBufSize]{};
        const size_t len = strlen(filePath);
        if (len == 0 || len >= sizeof(buf))
            return;
        memcpy(buf, filePath, len + 1);

        size_t startIdx = 1;
        for (size_t i = 0; i < len; ++i)
        {
            if (buf[i] == '/')
            {
                startIdx = i + 1;
                break;
            }
            if (buf[i] == ':' && i + 1 < len && buf[i + 1] == '/')
            {
                startIdx = i + 2;
                break;
            }
        }

        for (size_t i = startIdx; i < len; ++i)
        {
            if (buf[i] == '/')
            {
                buf[i] = '\0';
                ensureDirIfMissing(buf);
                buf[i] = '/';
            }
        }
    }

    u64 ComputeBufferFnv1a64(const void* data, u32 len)
    {
        if (!data || len == 0)
            return kFnv1a64Offset;
        return updateFnv1a64(kFnv1a64Offset, static_cast<const u8*>(data), len);
    }

    bool ComputeFileSizeAndFnv1a64(const char* path, u32& outSize, u64& outHash)
    {
        outSize = 0;
        outHash = kFnv1a64Offset;
        if (!path || path[0] == '\0')
            return false;

        File f;
        if (f.Open(path, FA_READ | FA_OPEN_EXISTING) != FR_OK)
            return false;

        const u32 declaredSize = static_cast<u32>(f.GetSize());
        auto buf = std::make_unique<u8[]>(kIoChunkBytes);
        u64 hash = kFnv1a64Offset;
        u32 totalRead = 0;
        bool ok = true;

        for (;;)
        {
            u32 bytesRead = 0;
            if (f.Read(buf.get(), kIoChunkBytes, bytesRead) != FR_OK)
            {
                ok = false;
                break;
            }
            if (bytesRead == 0)
                break;
            hash = updateFnv1a64(hash, buf.get(), bytesRead);
            totalRead += bytesRead;
        }

        if (f.Close() != FR_OK)
            ok = false;

        if (!ok || totalRead != declaredSize)
            return false;

        outSize = totalRead;
        outHash = hash;
        return true;
    }

    bool ValidateFileSizeAndFnv1a64(const char* path, u32 expectedSize, u64 expectedHash)
    {
        u32 actualSize = 0;
        u64 actualHash = 0;
        if (!ComputeFileSizeAndFnv1a64(path, actualSize, actualHash))
            return false;
        return actualSize == expectedSize && actualHash == expectedHash;
    }

    RecoverStatus RecoverValidatedStatus(const char* dstPath, FatFileValidator validator, void* ctx)
    {
        if (!dstPath || dstPath[0] == '\0')
            return RecoverStatus::BlockedCorrupt;

        FatFileValidator effectiveValidator = validator ? validator : validateNonEmptyFile;

        char partPath[kPathBufSize]{};
        char bakPath[kPathBufSize]{};
        if (!buildSidecarPath(dstPath, ".part", partPath, sizeof(partPath)) ||
            !buildSidecarPath(dstPath, ".bak", bakPath, sizeof(bakPath)))
        {
            return RecoverStatus::BlockedCorrupt;
        }

        const FatProbeStatus dstProbe = ProbeFile(dstPath);
        const FatProbeStatus bakProbe = ProbeFile(bakPath);
        const FatProbeStatus partProbe = ProbeFile(partPath);
        if (dstProbe == FatProbeStatus::Error ||
            bakProbe == FatProbeStatus::Error ||
            partProbe == FatProbeStatus::Error)
        {
            return RecoverStatus::BlockedCorrupt;
        }

        const bool dstExists = (dstProbe == FatProbeStatus::Regular);
        const bool bakExists = (bakProbe == FatProbeStatus::Regular);
        const bool partExists = (partProbe == FatProbeStatus::Regular);

        const bool dstValid = dstExists && effectiveValidator(dstPath, ctx);
        if (dstValid)
        {
            if (partExists)
                f_unlink(partPath);
            if (bakExists)
                f_unlink(bakPath);
            return RecoverStatus::Clean;
        }

        const bool bakValid = bakExists && effectiveValidator(bakPath, ctx);
        if (bakValid)
        {
            if (dstExists && f_unlink(dstPath) != FR_OK)
                return RecoverStatus::BlockedCorrupt;
            if (f_rename(bakPath, dstPath) != FR_OK)
                return RecoverStatus::BlockedCorrupt;
            if (!effectiveValidator(dstPath, ctx))
                return RecoverStatus::BlockedCorrupt;
            if (partExists)
                f_unlink(partPath);
            return RecoverStatus::RestoredBak;
        }

        const bool partValid = partExists && effectiveValidator(partPath, ctx);
        if (partValid)
        {
            if (dstExists && f_unlink(dstPath) != FR_OK)
                return RecoverStatus::BlockedCorrupt;
            if (f_rename(partPath, dstPath) != FR_OK)
                return RecoverStatus::BlockedCorrupt;
            if (!effectiveValidator(dstPath, ctx))
                return RecoverStatus::BlockedCorrupt;
            if (bakExists)
                f_unlink(bakPath);
            return RecoverStatus::PromotedPart;
        }

        if (dstExists || bakExists || partExists)
        {
            // Neither current, .bak, nor .part passed validation: preserve all evidence.
            return RecoverStatus::BlockedCorrupt;
        }

        return RecoverStatus::Clean;
    }

    bool RecoverValidated(const char* dstPath, FatFileValidator validator, void* ctx)
    {
        const RecoverStatus st = RecoverValidatedStatus(dstPath, validator, ctx);
        if (st == RecoverStatus::RestoredBak || st == RecoverStatus::PromotedPart)
            return true;
        if (st == RecoverStatus::Clean)
            return ProbeFile(dstPath) == FatProbeStatus::Regular;
        return false;
    }

    bool CommitValidatedPartWithBackup(
        const char* partPath,
        const char* dstPath,
        FatFileValidator validator,
        void* ctx,
        FatFileValidator genValidator,
        void* genCtx)
    {
        if (!partPath || partPath[0] == '\0' || !dstPath || dstPath[0] == '\0')
            return false;

        char bakPath[kPathBufSize]{};
        if (!buildSidecarPath(dstPath, ".bak", bakPath, sizeof(bakPath)))
        {
            f_unlink(partPath);
            return false;
        }

        FatFileValidator effectiveValidator = validator ? validator : validateNonEmptyFile;
        if (ProbeFile(partPath) != FatProbeStatus::Regular || !effectiveValidator(partPath, ctx))
        {
            f_unlink(partPath);
            return false;
        }

        const FatProbeStatus dstProbe = ProbeFile(dstPath);
        const FatProbeStatus bakProbe = ProbeFile(bakPath);
        if (dstProbe == FatProbeStatus::Error || bakProbe == FatProbeStatus::Error)
        {
            f_unlink(partPath);
            return false;
        }

        const bool hadOrig = (dstProbe == FatProbeStatus::Regular);
        const bool bakAlreadyExists = (bakProbe == FatProbeStatus::Regular);
        FatFileValidator oldCheck = genValidator ? genValidator : validateNonEmptyFile;
        bool movedDstToBak = false;
        bool keptPreexistingBak = false;

        if (hadOrig)
        {
            if (bakAlreadyExists)
            {
                if (!oldCheck(dstPath, genCtx) && oldCheck(bakPath, genCtx))
                {
                    // Preserve valid pre-existing .bak instead of clobbering it with corrupt dst,
                    // and never unlink .bak until the new successor is promoted and verified.
                    if (f_unlink(dstPath) != FR_OK)
                    {
                        f_unlink(partPath);
                        return false;
                    }
                    keptPreexistingBak = true;
                }
                else
                {
                    if (f_unlink(bakPath) != FR_OK)
                    {
                        f_unlink(partPath);
                        return false;
                    }
                    if (f_rename(dstPath, bakPath) != FR_OK)
                    {
                        f_unlink(partPath);
                        return false;
                    }
                    movedDstToBak = true;
                }
            }
            else
            {
                if (f_rename(dstPath, bakPath) != FR_OK)
                {
                    f_unlink(partPath);
                    return false;
                }
                movedDstToBak = true;
            }
        }
        else if (bakAlreadyExists)
        {
            // Never unlink a pre-existing valid .bak until part -> dst succeeds and verifies.
            keptPreexistingBak = true;
        }

        if (f_rename(partPath, dstPath) != FR_OK)
        {
            if (movedDstToBak && ProbeFile(dstPath) == FatProbeStatus::Absent &&
                ProbeFile(bakPath) == FatProbeStatus::Regular)
            {
                f_rename(bakPath, dstPath);
            }
            f_unlink(partPath);
            return false;
        }

        // Independently reopen dstPath and validate before dropping .bak.
        if (!effectiveValidator(dstPath, ctx))
        {
            f_unlink(dstPath);
            if (movedDstToBak && ProbeFile(bakPath) == FatProbeStatus::Regular)
                f_rename(bakPath, dstPath);
            return false;
        }

        if ((movedDstToBak || keptPreexistingBak) && ProbeFile(bakPath) == FatProbeStatus::Regular)
            f_unlink(bakPath);
        return true;
    }

    bool WriteValidated(
        const char* dstPath,
        const void* data,
        u32 len,
        FatFileValidator extraValidator,
        void* extraCtx)
    {
        if (!dstPath || dstPath[0] == '\0')
            return false;
        if (len > 0 && !data)
            return false;

        char partPath[kPathBufSize]{};
        if (!buildSidecarPath(dstPath, ".part", partPath, sizeof(partPath)))
            return false;

        EnsureParentDirectories(dstPath);

        {
            File f;
            if (f.Open(partPath, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
                return false;

            u32 offset = 0;
            const u8* bytes = static_cast<const u8*>(data);
            bool ok = true;
            while (offset < len)
            {
                const u32 chunk = ((len - offset) < kIoChunkBytes) ? (len - offset) : kIoChunkBytes;
                u32 wrote = 0;
                if (f.Write(bytes + offset, chunk, wrote) != FR_OK || wrote != chunk)
                {
                    ok = false;
                    break;
                }
                offset += wrote;
            }

            if (ok && f.Sync() != FR_OK)
                ok = false;
            if (f.Close() != FR_OK)
                ok = false;

            if (!ok)
            {
                f_unlink(partPath);
                return false;
            }
        }

        ExpectedHashContext verifyCtx{
            len,
            ComputeBufferFnv1a64(data, len),
            extraValidator,
            extraCtx
        };
        return CommitValidatedPartWithBackup(
            partPath,
            dstPath,
            validateExpectedHashAndExtra,
            &verifyCtx,
            extraValidator,
            extraCtx);
    }

    bool CopyAndVerify(const char* srcPath, const char* dstPath)
    {
        if (!srcPath || srcPath[0] == '\0' || !dstPath || dstPath[0] == '\0')
            return false;
        if (!isRegularFile(srcPath))
            return false;

        char partPath[kPathBufSize]{};
        if (!buildSidecarPath(dstPath, ".part", partPath, sizeof(partPath)))
            return false;

        EnsureParentDirectories(dstPath);

        u32 expectedSize = 0;
        u64 expectedHash = kFnv1a64Offset;

        {
            File src;
            if (src.Open(srcPath, FA_READ | FA_OPEN_EXISTING) != FR_OK)
                return false;

            File dst;
            if (dst.Open(partPath, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
                return false;

            auto buf = std::make_unique<u8[]>(kIoChunkBytes);
            const u32 declaredSize = static_cast<u32>(src.GetSize());
            u32 remaining = declaredSize;
            bool ok = true;

            while (remaining > 0)
            {
                const u32 chunk = (remaining < kIoChunkBytes) ? remaining : kIoChunkBytes;
                u32 readBytes = 0;
                u32 writtenBytes = 0;
                if (src.Read(buf.get(), chunk, readBytes) != FR_OK || readBytes != chunk ||
                    dst.Write(buf.get(), readBytes, writtenBytes) != FR_OK || writtenBytes != readBytes)
                {
                    ok = false;
                    break;
                }
                expectedHash = updateFnv1a64(expectedHash, buf.get(), readBytes);
                expectedSize += readBytes;
                remaining -= readBytes;
            }

            if (ok && dst.Sync() != FR_OK)
                ok = false;
            if (src.Close() != FR_OK)
                ok = false;
            if (dst.Close() != FR_OK)
                ok = false;

            if (!ok || expectedSize != declaredSize)
            {
                f_unlink(partPath);
                return false;
            }
        }

        ExpectedHashContext verifyCtx{
            expectedSize,
            expectedHash,
            nullptr,
            nullptr
        };
        return CommitValidatedPartWithBackup(
            partPath,
            dstPath,
            validateExpectedHashAndExtra,
            &verifyCtx,
            nullptr,
            nullptr);
    }
}
