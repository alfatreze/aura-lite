#pragma once
#include <string.h>
#include <nds/ndstypes.h>

static inline void dma_ntrCopy32(int, const void* src, void* dst, u32 length)
{
    if (src && dst && length > 0)
        memcpy(dst, src, length);
}

static inline void dma_ntrCopy16(int, const void* src, void* dst, u32 length)
{
    if (src && dst && length > 0)
        memcpy(dst, src, length);
}
