#include "common.h"
#include <algorithm>
#include <nds/arm9/cache.h>
#include "core/math/ColorConverter.h"
#include "UnknownFileCover.h"

namespace
{
    alignas(32) u8 sSynthBitmap[128 * 96];
    alignas(32) u16 sSynthPalette[256];
    bool sSynthReady = false;

    void ensureSynthesizedCover()
    {
        if (sSynthReady)
            return;

        // Palette:
        // 0..31: rich twilight plum->violet diagonal gradient
        // 32: DS plastic spine highlight, 33: DS spine dark edge, 34: soft inner ring/star emblem
        for (int i = 0; i < 32; ++i)
        {
            u8 r = static_cast<u8>(46 + (i * 86) / 31);
            u8 g = static_cast<u8>(32 + (i * 60) / 31);
            u8 b = static_cast<u8>(72 + (i * 110) / 31);
            sSynthPalette[i] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(Rgb8(r, g, b)));
        }
        sSynthPalette[32] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(Rgb8(236, 224, 244)));
        sSynthPalette[33] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(Rgb8(28, 20, 40)));
        sSynthPalette[34] = ColorConverter::ToXBGR555(Rgb<5, 5, 5>(Rgb8(255, 168, 208)));

        for (int y = 0; y < 96; ++y)
        {
            u8* row = sSynthBitmap + (95 - y) * 128;
            for (int x = 0; x < 128; ++x)
            {
                if (x >= 106)
                {
                    row[x] = 0;
                    continue;
                }
                if (x < 11)
                {
                    row[x] = (x == 0 || x == 10 || y == 0 || y == 95) ? 33 : 32;
                }
                else if (x >= 104 || y <= 1 || y >= 94)
                {
                    row[x] = 33;
                }
                else
                {
                    int dx = x - 58;
                    int dy = y - 48;
                    int manh = std::abs(dx) + std::abs(dy);
                    if (manh >= 14 && manh <= 17)
                        row[x] = 32;
                    else if (manh < 10)
                        row[x] = 34;
                    else
                    {
                        int stripe = ((x + y) / 10) & 1 ? 4 : 0;
                        row[x] = static_cast<u8>(std::clamp((y * 26) / 96 + stripe, 0, 31));
                    }
                }
            }
        }

        DC_FlushRange(sSynthBitmap, sizeof(sSynthBitmap));
        DC_FlushRange(sSynthPalette, sizeof(sSynthPalette));
        sSynthReady = true;
    }
}

const void* UnknownFileCover::GetBitmapData()
{
    ensureSynthesizedCover();
    return sSynthBitmap;
}

const void* UnknownFileCover::GetPaletteData()
{
    ensureSynthesizedCover();
    return sSynthPalette;
}
