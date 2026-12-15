#pragma once

/// @brief Interface for managing and allocating vram.
class IVramManager
{
public:
    virtual ~IVramManager() = 0;

    /// @brief Allocates a block of vram of the given length.
    /// @param length The size to allocate.
    /// @return The vram offset of the allocated block.
    virtual u32 Alloc(u32 length) = 0;

    /// @brief Converts the vram offset to a vram pointer.
    /// @param offset The offset to convert.
    /// @return The pointer corresponding to the vram offset.
    virtual vu16* GetVramAddress(u32 offset) const = 0;
};

inline IVramManager::~IVramManager() { }

/// @brief Copies word-aligned tile data to VRAM via CPU stores (safe from DTCM stack buffers).
inline void CopyCpu32ToVram(const void* src, vu16* dst, u32 byteSize)
{
    const u32* s = static_cast<const u32*>(src);
    vu32* d = reinterpret_cast<vu32*>(dst);
    u32 words = byteSize >> 2;
    for (u32 i = 0; i < words; ++i)
        d[i] = s[i];
}
