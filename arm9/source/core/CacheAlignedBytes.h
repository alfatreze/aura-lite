#pragma once
#include "common.h"
#include <memory>
#include <new>

// Explicitly aligned array allocations require the matching aligned delete.
namespace {
struct ReleaseCacheAlignedBytes
{
    void operator()(u8* data) const noexcept
    {
        ::operator delete[](data, cache_align);
    }
};
using CacheAlignedBytes = std::unique_ptr<u8[], ReleaseCacheAlignedBytes>;

inline CacheAlignedBytes allocateCacheAlignedBytes(u32 size)
{
    return CacheAlignedBytes(static_cast<u8*>(::operator new[](size, cache_align)));
}
}
