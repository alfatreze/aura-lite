#pragma once
#include <nds/ndstypes.h>
#include "rtcIpc.h"

struct MaterialColorScheme;

/// @brief Renders an elevated 106x96 M3 Sakura-style monthly mini-calendar
///        into an 8bpp indexed buffer + 256-color palette for Sub BG3 cover slot reuse.
class MiniCalendarRenderer
{
public:
    static constexpr int WIDTH = 106;
    static constexpr int HEIGHT = 96;
    static constexpr int STRIDE = 128;

    static void Render(const rtc_datetime_t& dateTime, const MaterialColorScheme& colorScheme,
        u8* outBitmap128x96, u16* outPalette256);
};
