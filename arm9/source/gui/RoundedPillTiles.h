#pragma once
#include <string.h>
#include <nds/ndstypes.h>
#include <nds/arm9/cache.h>
#include "gui/GraphicsContext.h"
#include "gui/OamBuilder.h"

/// @brief Generates and draws crisp 4bpp rounded pill/keycap OBJ tiles with zero external GFX assets.
class RoundedPillTiles
{
public:
    static constexpr u32 CAP64x32_BYTES = 1024; // 64x32 @ 4bpp
    static constexpr u32 TILE32x16_BYTES = 256; // 32x16 @ 4bpp

    static void BuildWidePill18(u32* outLeft1024, u32* outMid1024)
    {
        memset(outLeft1024, 0, CAP64x32_BYTES);
        for (int y = 0; y < 18; ++y)
        {
            int inset = (y == 0 || y == 17) ? 3 : ((y == 1 || y == 16) ? 1 : 0);
            for (int x = inset; x < 64; ++x)
            {
                SetPixel4bpp(outLeft1024, 8, x, y, 15);
            }
        }
        DC_FlushRange(outLeft1024, CAP64x32_BYTES);

        memset(outMid1024, 0, CAP64x32_BYTES);
        for (int ty = 0; ty < 3; ++ty)
        {
            int rows = (ty == 2) ? 2 : 8;
            for (int tx = 0; tx < 8; ++tx)
            {
                int tileIdx = ty * 8 + tx;
                for (int r = 0; r < rows; ++r)
                    outMid1024[tileIdx * 8 + r] = 0xFFFFFFFFu;
            }
        }
        DC_FlushRange(outMid1024, CAP64x32_BYTES);
    }

    static void BuildSmallPill16(u32* outCap256, u32* outMid256, u32* outKey21_256)
    {
        // Left half cap 32x16 (rounded left corners)
        memset(outCap256, 0, TILE32x16_BYTES);
        for (int y = 0; y < 16; ++y)
        {
            int inset = (y == 0 || y == 15) ? 2 : ((y == 1 || y == 14) ? 1 : 0);
            for (int x = inset; x < 32; ++x)
                SetPixel4bpp(outCap256, 4, x, y, 15);
        }
        DC_FlushRange(outCap256, TILE32x16_BYTES);

        // Solid 32x16 fill
        for (u32 i = 0; i < TILE32x16_BYTES / 4; ++i)
            outMid256[i] = 0xFFFFFFFFu;
        DC_FlushRange(outMid256, TILE32x16_BYTES);

        // Single 21x16 keycap (for Search keyboard 21px letter tiles)
        memset(outKey21_256, 0, TILE32x16_BYTES);
        for (int y = 0; y < 16; ++y)
        {
            int inset = (y == 0 || y == 15) ? 2 : ((y == 1 || y == 14) ? 1 : 0);
            for (int x = inset; x < 21 - inset; ++x)
                SetPixel4bpp(outKey21_256, 4, x, y, 15);
        }
        DC_FlushRange(outKey21_256, TILE32x16_BYTES);
    }

    /// @brief Draws an exact-width rounded 16px pill using 32x16 OAM sprites from BuildSmallPill16.
    static void DrawPill32x16(GraphicsContext& gc, int x, int y, int width,
        u32 capVramOffset, u32 midVramOffset, u32 palRow)
    {
        if (width <= 32)
        {
            auto oam = gc.GetOamManager().AllocOams(1);
            OamBuilder::OamWithSize<32, 16>(x, y, midVramOffset >> 7)
                .WithPalette16(palRow)
                .WithPriority(gc.GetPriority())
                .Build(oam[0]);
            return;
        }
        if (width <= 64)
        {
            auto oams = gc.GetOamManager().AllocOams(2);
            OamBuilder::OamWithSize<32, 16>(x, y, capVramOffset >> 7)
                .WithPalette16(palRow)
                .WithPriority(gc.GetPriority())
                .Build(oams[0]);
            OamBuilder::OamWithSize<32, 16>(x + width - 32, y, capVramOffset >> 7)
                .WithPalette16(palRow)
                .WithHFlip()
                .WithPriority(gc.GetPriority())
                .Build(oams[1]);
            return;
        }

        int mids = (width - 64 + 31) / 32;
        auto oams = gc.GetOamManager().AllocOams(2 + mids);
        OamBuilder::OamWithSize<32, 16>(x, y, capVramOffset >> 7)
            .WithPalette16(palRow)
            .WithPriority(gc.GetPriority())
            .Build(oams[0]);
        for (int m = 0; m < mids; ++m)
        {
            OamBuilder::OamWithSize<32, 16>(x + 32 + m * 32, y, midVramOffset >> 7)
                .WithPalette16(palRow)
                .WithPriority(gc.GetPriority())
                .Build(oams[1 + m]);
        }
        OamBuilder::OamWithSize<32, 16>(x + width - 32, y, capVramOffset >> 7)
            .WithPalette16(palRow)
            .WithHFlip()
            .WithPriority(gc.GetPriority())
            .Build(oams[1 + mids]);
    }

private:
    static void SetPixel4bpp(u32* words, int tilesPerRow, int x, int y, u8 val)
    {
        int tx = x >> 3;
        int ty = y >> 3;
        int tileIdx = ty * tilesPerRow + tx;
        int byteOff = tileIdx * 32 + (y & 7) * 4 + ((x & 7) >> 1);
        u8* bytes = reinterpret_cast<u8*>(words);
        if (x & 1)
            bytes[byteOff] = static_cast<u8>((bytes[byteOff] & 0x0F) | (val << 4));
        else
            bytes[byteOff] = static_cast<u8>((bytes[byteOff] & 0xF0) | (val & 0x0F));
    }
};
