#include "common.h"
#include <nds/arm9/cache.h>
#include <libtwl/dma/dmaNitro.h>
#include "core/math/ColorConverter.h"
#include "core/math/RgbMixer.h"
#include "gui/GraphicsContext.h"
#include "gui/IVramManager.h"
#include "gui/OamBuilder.h"
#include "gui/PaletteManager.h"
#include "gui/palette/DirectPalette.h"
#include "themes/material/MaterialColorScheme.h"
#include "GiftBoxIcon.h"

namespace
{
    constexpr int ICON_W = 32;
    constexpr int ICON_H = 32;
    constexpr int TILE_COUNT = 16; // 4 x 4 8x8 4bpp tiles = 512 bytes

    void setPixel4bpp(u8* tiles, int x, int y, u8 colorIdx)
    {
        if (x < 0 || x >= ICON_W || y < 0 || y >= ICON_H)
            return;
        int tx = x >> 3;
        int ty = y >> 3;
        int lx = x & 7;
        int ly = y & 7;
        int byteIdx = (ty * 4 + tx) * 32 + ly * 4 + (lx >> 1);
        if (lx & 1)
            tiles[byteIdx] = static_cast<u8>((tiles[byteIdx] & 0x0F) | ((colorIdx & 0x0F) << 4));
        else
            tiles[byteIdx] = static_cast<u8>((tiles[byteIdx] & 0xF0) | (colorIdx & 0x0F));
    }

    void fillBox(u8* tiles, int x0, int y0, int x1, int y1, u8 colorIdx)
    {
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x)
                setPixel4bpp(tiles, x, y, colorIdx);
    }

    void buildGiftTiles(u8* tiles)
    {
        memset(tiles, 0, TILE_COUNT * 32);

        // Soft 1px outer silhouette border (palette index 1)
        fillBox(tiles, 3, 8, 28, 13, 1);
        fillBox(tiles, 4, 14, 27, 29, 1);

        // Lid (color 3 top, color 4 underside shadow)
        fillBox(tiles, 4, 9, 27, 12, 3);
        fillBox(tiles, 4, 13, 27, 13, 4);

        // Gift body (color 2)
        fillBox(tiles, 5, 14, 26, 28, 2);

        // Subtle left-edge inner highlight on lid & body (color 7)
        for (int y = 9; y <= 11; ++y)
            setPixel4bpp(tiles, 5, y, 7);
        for (int y = 15; y <= 27; ++y)
            setPixel4bpp(tiles, 6, y, 3);

        // Horizontal ribbon band across body (color 5 + top sheen 6)
        fillBox(tiles, 5, 19, 26, 22, 5);
        fillBox(tiles, 5, 19, 26, 19, 6);

        // Vertical ribbon band from lid to bottom (color 5 + left sheen 6)
        fillBox(tiles, 14, 9, 17, 28, 5);
        for (int y = 9; y <= 28; ++y)
            setPixel4bpp(tiles, 14, y, 6);

        // Twin-loop ribbon bow on top (y = 2..8)
        // Left loop
        fillBox(tiles, 7, 3, 13, 7, 5);
        fillBox(tiles, 8, 3, 12, 4, 6);
        fillBox(tiles, 9, 5, 11, 6, 0); // open loop cutout
        // Right loop
        fillBox(tiles, 18, 3, 24, 7, 5);
        fillBox(tiles, 19, 3, 23, 4, 6);
        fillBox(tiles, 20, 5, 22, 6, 0); // open loop cutout
        // Center bow knot
        fillBox(tiles, 13, 4, 18, 8, 5);
        fillBox(tiles, 14, 5, 17, 7, 6);
        setPixel4bpp(tiles, 15, 5, 7);
        setPixel4bpp(tiles, 16, 5, 7);

        // Crisp 3DS sparkle glint on top-left corner of lid
        setPixel4bpp(tiles, 6, 10, 7);
        setPixel4bpp(tiles, 7, 10, 7);
    }
}

void GiftBoxIcon::UploadGraphics()
{
    if (!_vramAddress)
        return;

    alignas(32) u8 tileBuffer[TILE_COUNT * 32];
    buildGiftTiles(tileBuffer);
    CopyCpu32ToVram(tileBuffer, static_cast<vu16*>(_vramAddress), sizeof(tileBuffer));
}

void GiftBoxIcon::Draw(GraphicsContext& graphicsContext, const Rgb<8, 8, 8>& backgroundColor)
{
    u16 pltt[16] = { };
    const Rgb<8, 8, 8> boxColor = _materialColorScheme
        ? _materialColorScheme->tertiaryContainer
        : Rgb<8, 8, 8>(248, 205, 220);
    const Rgb<8, 8, 8> ribbonColor = _materialColorScheme
        ? _materialColorScheme->primary
        : Rgb<8, 8, 8>(228, 72, 130);
    const Rgb<8, 8, 8> brightSurface = _materialColorScheme
        ? _materialColorScheme->surfaceBright
        : Rgb<8, 8, 8>(255, 255, 255);
    const Rgb<8, 8, 8> onPrim = _materialColorScheme
        ? _materialColorScheme->onPrimary
        : Rgb<8, 8, 8>(255, 255, 255);

    auto borderColor = RgbMixer::Lerp(backgroundColor, ribbonColor, 35, 100);
    auto lidColor = RgbMixer::Lerp(boxColor, brightSurface, 32, 100);
    auto seamColor = RgbMixer::Lerp(boxColor, ribbonColor, 38, 100);
    auto ribbonHi = RgbMixer::Lerp(ribbonColor, onPrim, 32, 100);
    auto glintColor = RgbMixer::Lerp(lidColor, onPrim, 75, 100);

    pltt[0] = 0x0000;
    pltt[1] = ColorConverter::ToGBGR565(borderColor);
    pltt[2] = ColorConverter::ToGBGR565(boxColor);
    pltt[3] = ColorConverter::ToGBGR565(lidColor);
    pltt[4] = ColorConverter::ToGBGR565(seamColor);
    pltt[5] = ColorConverter::ToGBGR565(ribbonColor);
    pltt[6] = ColorConverter::ToGBGR565(ribbonHi);
    pltt[7] = ColorConverter::ToGBGR565(glintColor);

    u32 palRow = graphicsContext.GetPaletteManager().AllocRow(
        DirectPalette(pltt), std::max(0, _position.y - 1), _position.y + ICON_H);

    // Subtle 3DS gift box gentle idle hop (~0 or -1 px every ~1s) + unwrap anticipation shake
    int hop = ((_frame >> 4) & 3) == 1 ? -1 : 0;

    auto oam = graphicsContext.GetOamManager().AllocOams(1);
    OamBuilder::OamWithSize<32, 32>(_position.x + _shakeOffset, _position.y + hop, _vramOffset >> 7)
        .WithPalette16(palRow)
        .WithPriority(graphicsContext.GetPriority())
        .Build(oam[0]);
}
