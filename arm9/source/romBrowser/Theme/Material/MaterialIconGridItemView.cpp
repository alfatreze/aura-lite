#include "common.h"
#include <algorithm>
#include <string.h>
#include <nds/arm9/cache.h>
#include <libtwl/gfx/gfx.h>
#include "gui/PaletteManager.h"
#include "gui/OamManager.h"
#include "gui/OamBuilder.h"
#include "gui/IVramManager.h"
#include "gui/VramContext.h"
#include "gui/GraphicsContext.h"
#include "gui/Gx.h"
#include "iconCell2.h"
#include "iconCell3.h"
#include "core/math/ColorConverter.h"
#include "core/math/RgbMixer.h"
#include "themes/material/MaterialColorScheme.h"
#include "gui/palette/DirectPalette.h"
#include "MaterialIconGridItemView.h"

namespace
{
    void setPixel4(u8* tiles, int x, int y, u8 val)
    {
        if (x < 0 || x >= 16 || y < 0 || y >= 16)
            return;
        int tx = x >> 3;
        int ty = y >> 3;
        int lx = x & 7;
        int ly = y & 7;
        int idx = (ty * 2 + tx) * 32 + ly * 4 + (lx >> 1);
        if (lx & 1)
            tiles[idx] = static_cast<u8>((tiles[idx] & 0x0F) | ((val & 0x0F) << 4));
        else
            tiles[idx] = static_cast<u8>((tiles[idx] & 0xF0) | (val & 0x0F));
    }

    // 11x11 inlaid circular heart gem in top-left of a 16x16 OAM sprite:
    // Color 1 = dark/rim ring, Color 2 = backing fill, Color 3 = bright heart core
    void buildFavGemTiles(u8* tiles)
    {
        memset(tiles, 0, 128);
        static constexpr const char* kSprite[11] = {
            "...11111...",
            "..1222221..",
            ".123323321.",
            "12333333321",
            "12333333321",
            "12333333321",
            "12233333221",
            ".122333221.",
            "..1223221..",
            "...12221...",
            "....111....",
        };
        for (int y = 0; y < 11; ++y)
        {
            for (int x = 0; x < 11; ++x)
            {
                char ch = kSprite[y][x];
                if (ch == '1') setPixel4(tiles, x, y, 1);
                else if (ch == '2') setPixel4(tiles, x, y, 2);
                else if (ch == '3') setPixel4(tiles, x, y, 3);
            }
        }
    }

    inline void emitScreenQuad(int x0, int y0, int x1, int y1, s16 z, const Rgb<5, 5, 5>& col, u8 alpha, u32 polyId)
    {
        Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_FRONT,
            false, false, false, GX_DEPTH_FUNC_LESS, false, alpha, polyId);
        Gx::Begin(GX_PRIMITIVE_QUAD);
        Gx::Color(col);
        gx_vtx16(static_cast<s16>(x0 << 6), static_cast<s16>(y0 << 3), static_cast<s16>(z << 6));
        gx_vtx16(static_cast<s16>(x0 << 6), static_cast<s16>(y1 << 3), static_cast<s16>(z << 6));
        gx_vtx16(static_cast<s16>(x1 << 6), static_cast<s16>(y1 << 3), static_cast<s16>(z << 6));
        gx_vtx16(static_cast<s16>(x1 << 6), static_cast<s16>(y0 << 3), static_cast<s16>(z << 6));
        Gx::End();
    }
}

void MaterialIconGridItemView::Draw(GraphicsContext& graphicsContext)
{
    if (!graphicsContext.IsVisible(Rectangle(_position.x - 2, _position.y - 2, 48, 48)))
        return;

    bool active = (_isFocused || _inputHandler.IsPenDown());
    int iconX = 6 + _position.x;
    int iconY = 6 + _position.y - (active ? 1 : 0);

    // Aura 2.0: Borderless unfocused icons; ONLY the focused icon receives a crisp tight glow ring!
    if (active)
    {
        int gx0 = _position.x + 2;
        int gy0 = _position.y + 1;
        int gx1 = gx0 + 40;
        int gy1 = gy0 + 40;

        Gx::MtxIdentity();
        Gx::TexImageParam(0, false, false, false, false, GX_TEXSIZE_8,
            GX_TEXSIZE_8, GX_TEXFMT_NONE, false, GX_TEXGEN_NONE);

        Rgb<5, 5, 5> ringCol(_materialColorScheme->primary);
        Rgb<5, 5, 5> fillCol(RgbMixer::Lerp(_materialColorScheme->inverseOnSurface, _materialColorScheme->primary, 28, 100));

        // Soft inner accent wash
        emitScreenQuad(gx0 + 1, gy0 + 1, gx1 - 1, gy1 - 1, 455, fillCol, 14, 18);
        // Tight crisp 1px focus outline
        emitScreenQuad(gx0 + 2, gy0, gx1 - 2, gy0 + 1, 450, ringCol, 28, 19);
        emitScreenQuad(gx0 + 2, gy1 - 1, gx1 - 2, gy1, 450, ringCol, 28, 19);
        emitScreenQuad(gx0, gy0 + 2, gx0 + 1, gy1 - 2, 450, ringCol, 28, 19);
        emitScreenQuad(gx1 - 1, gy0 + 2, gx1, gy1 - 2, 450, ringCol, 28, 19);
        // Chamfered corners
        emitScreenQuad(gx0 + 1, gy0 + 1, gx0 + 2, gy0 + 2, 450, ringCol, 24, 19);
        emitScreenQuad(gx1 - 2, gy0 + 1, gx1 - 1, gy0 + 2, 450, ringCol, 24, 19);
        emitScreenQuad(gx0 + 1, gy1 - 2, gx0 + 2, gy1 - 1, 450, ringCol, 24, 19);
        emitScreenQuad(gx1 - 2, gy1 - 2, gx1 - 1, gy1 - 1, 450, ringCol, 24, 19);
        Gx::Color(31, 31, 31);
    }

    auto backdropApprox = active
        ? RgbMixer::Lerp(_materialColorScheme->inverseOnSurface, _materialColorScheme->primary, 24, 100)
        : _materialColorScheme->inverseOnSurface;

    if (_icon)
    {
        _icon->SetPosition(iconX, iconY);
        _icon->Draw(graphicsContext, backdropApprox);
    }

    if (_isFavorite && _favGemVramOffset != 0)
    {
        int gemX = iconX + 20;
        int gemY = iconY + 20;
        u16 gemPltt[16] = { };
        gemPltt[0] = 0x0000;
        gemPltt[1] = ColorConverter::ToGBGR565(RgbMixer::Lerp(_materialColorScheme->primary, _materialColorScheme->onSurface, 40, 100));
        gemPltt[2] = ColorConverter::ToGBGR565(Rgb<8, 8, 8>(22, 14, 30));
        gemPltt[3] = ColorConverter::ToGBGR565(Rgb<8, 8, 8>(255, 118, 174));
        u32 gemPalRow = graphicsContext.GetPaletteManager().AllocRow(
            DirectPalette(gemPltt), _position.y + 25, _position.y + 41);
        gfx_oam_entry_t* gemOam = graphicsContext.GetOamManager().AllocOams(1);
        OamBuilder::OamWithSize<16, 16>(gemX, gemY, _favGemVramOffset >> 7)
            .WithPalette16(gemPalRow)
            .WithPriority(graphicsContext.GetPriority())
            .Build(gemOam[0]);
    }
}

MaterialIconGridItemView::VramToken MaterialIconGridItemView::UploadGraphics(const VramContext& vramContext)
{
    const auto objVramManager = vramContext.GetObjVramManager();
    u32 vramOffset = 0;
    u32 favOffset = 0;
    if (objVramManager)
    {
        vramOffset = objVramManager->Alloc(iconCell3TilesLen);
        dma_ntrCopy32(3, iconCell3Tiles, objVramManager->GetVramAddress(vramOffset), iconCell3TilesLen);

        alignas(32) u8 gemTiles[128];
        buildFavGemTiles(gemTiles);
        favOffset = objVramManager->Alloc(sizeof(gemTiles));
        CopyCpu32ToVram(gemTiles, objVramManager->GetVramAddress(favOffset), sizeof(gemTiles));
    }

    return MaterialIconGridItemView::VramToken(vramOffset, favOffset);
}
