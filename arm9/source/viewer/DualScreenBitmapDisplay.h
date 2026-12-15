#pragma once
#include <nds/ndstypes.h>

/// @brief Shared dual-screen 16-bit BG3 bitmap display controller for full-screen viewers
///        with tear-free VBlank DMA presentation and smooth fade transitions.
class DualScreenBitmapDisplay
{
public:
    void Initialize(const u16* initialTop, const u16* initialBottom);
    void Present(const u16* topBackBuf, const u16* bottomBackBuf) const;
    void FadeOut();
};
