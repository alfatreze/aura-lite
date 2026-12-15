#include "common.h"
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
#include "core/math/ColorConverter.h"
#include "core/math/RgbMixer.h"
#include "themes/material/MaterialColorScheme.h"
#include "themes/IFontRepository.h"
#include "bannerListItemBg0.h"
#include "bannerListItemBg1.h"
#include "bannerListItemBg2.h"
#include "gui/palette/GradientPalette.h"
#include "gui/palette/DirectPalette.h"
#include "gui/views/Label2DView.h"
#include "MaterialBannerListItemView.h"

namespace
{
    void setHeartPx(u8* tiles, int x, int y, u8 val)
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

    void buildListFavHeartTiles(u8* tiles)
    {
        memset(tiles, 0, 128);
        static constexpr const char* kHeart[9] = {
            ".11...11.",
            "1221.1221",
            "122212221",
            "122222221",
            ".1222221.",
            "..12221..",
            "...121...",
            "....1....",
            ".........",
        };
        for (int y = 0; y < 9; ++y)
            for (int x = 0; x < 9; ++x)
                if (kHeart[y][x] == '1') setHeartPx(tiles, x, y, 1);
                else if (kHeart[y][x] == '2') setHeartPx(tiles, x, y, 2);
    }
}

MaterialBannerListItemView::MaterialBannerListItemView(std::unique_ptr<IRomBrowserItemViewModel> viewModel,
    const MaterialColorScheme* materialColorScheme, const IFontRepository* fontRepository)
    : BannerListItemView(std::move(viewModel),
        Label2DView::CreateShared(136, 16, 128, fontRepository->GetFont(FontType::Medium10)),
        Label2DView::CreateShared(136, 16, 128, fontRepository->GetFont(FontType::Regular10)),
        Label2DView::CreateShared(136, 16, 128, fontRepository->GetFont(FontType::Regular10)))
    , _materialColorScheme(materialColorScheme) { }

void MaterialBannerListItemView::Draw(GraphicsContext& graphicsContext)
{
    if (_position.y < -8 || _position.y + 40 > 164 ||
        !graphicsContext.IsVisible(Rectangle(_position.x - 2, _position.y - 2, 207, 48)))
        return;

    bool highlighted = (_isFocused || _inputHandler.IsPenDown());
    auto cardFill = highlighted
        ? RgbMixer::Lerp(_materialColorScheme->surfaceBright, _materialColorScheme->primary, 20, 100)
        : _materialColorScheme->surfaceBright;
    auto borderCol = highlighted
        ? _materialColorScheme->primary
        : RgbMixer::Lerp(_materialColorScheme->inverseOnSurface, _materialColorScheme->onSurface, 20, 100);

    // Draw clean Aura card in 3D GX (avoids VCount OBJ palette row crowding so NdsFileIcon keeps vivid true colors!)
    {
        int x0 = _position.x;
        int y0 = _position.y;
        int x1 = x0 + 204;
        int y1 = y0 + 44;

        Gx::MtxIdentity();
        Gx::TexImageParam(0, false, false, false, false, GX_TEXSIZE_8,
            GX_TEXSIZE_8, GX_TEXFMT_NONE, false, GX_TEXGEN_NONE);

        auto emitQ = [](int ax0, int ay0, int ax1, int ay1, s16 z, const Rgb<5, 5, 5>& col, u8 alpha, u32 polyId)
        {
            Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_FRONT,
                false, false, false, GX_DEPTH_FUNC_LESS, false, alpha, polyId);
            Gx::Begin(GX_PRIMITIVE_QUAD);
            Gx::Color(col);
            gx_vtx16(static_cast<s16>(ax0 << 6), static_cast<s16>(ay0 << 3), static_cast<s16>(z << 6));
            gx_vtx16(static_cast<s16>(ax0 << 6), static_cast<s16>(ay1 << 3), static_cast<s16>(z << 6));
            gx_vtx16(static_cast<s16>(ax1 << 6), static_cast<s16>(ay1 << 3), static_cast<s16>(z << 6));
            gx_vtx16(static_cast<s16>(ax1 << 6), static_cast<s16>(ay0 << 3), static_cast<s16>(z << 6));
            Gx::End();
        };

        Rgb<5, 5, 5> fill5(cardFill);
        Rgb<5, 5, 5> rim5(borderCol);
        emitQ(x0 + 2, y0 + 1, x1 - 2, y1 - 1, 455, fill5, highlighted ? 27 : 22, 30);
        emitQ(x0 + 2, y0, x1 - 2, y0 + 1, 450, rim5, highlighted ? 28 : 16, 31);
        emitQ(x0 + 2, y1 - 1, x1 - 2, y1, 450, rim5, highlighted ? 28 : 16, 31);
        emitQ(x0, y0 + 2, x0 + (highlighted ? 2 : 1), y1 - 2, 450, rim5, highlighted ? 30 : 16, 31);
        emitQ(x1 - 1, y0 + 2, x1, y1 - 2, 450, rim5, highlighted ? 28 : 16, 31);
        Gx::Color(31, 31, 31);
    }

    auto textFg = _materialColorScheme->onSurface;
    auto subFg = highlighted ? _materialColorScheme->onSurface : _materialColorScheme->onSurfaceVariant;
    _firstLine->SetBackgroundColor(cardFill);
    _firstLine->SetForegroundColor(textFg);
    _secondLine->SetBackgroundColor(cardFill);
    _secondLine->SetForegroundColor(subFg);
    _thirdLine->SetBackgroundColor(cardFill);
    _thirdLine->SetForegroundColor(subFg);

    if (_lines == 1)
    {
        _firstLine->SetPosition(_position.x + 6 + 32 + 6, _position.y + 14);
    }
    else if (_lines == 2)
    {
        _firstLine->SetPosition(_position.x + 6 + 32 + 6, _position.y + 7);
        _secondLine->SetPosition(_position.x + 6 + 32 + 6, _position.y + 21);
    }
    else
    {
        _firstLine->SetPosition(_position.x + 6 + 32 + 6, _position.y + 2);
        _secondLine->SetPosition(_position.x + 6 + 32 + 6, _position.y + 14);
        _thirdLine->SetPosition(_position.x + 6 + 32 + 6, _position.y + 26);
    }

    if (_lines >= 1)
        _firstLine->Draw(graphicsContext);
    if (_lines >= 2)
        _secondLine->Draw(graphicsContext);
    if (_lines >= 3)
        _thirdLine->Draw(graphicsContext);

    if (_isFavorite && _favHeartVramOffset != 0)
    {
        int hx = _position.x + 188;
        int hy = _position.y + 17;
        u16 heartPltt[16] = { };
        heartPltt[0] = 0x0000;
        heartPltt[1] = ColorConverter::ToGBGR565(Rgb<8, 8, 8>(255, 118, 174));
        heartPltt[2] = ColorConverter::ToGBGR565(Rgb<8, 8, 8>(255, 178, 212));
        u32 heartPalRow = graphicsContext.GetPaletteManager().AllocRow(
            DirectPalette(heartPltt), hy, hy + 16);
        auto* heartOam = graphicsContext.GetOamManager().AllocOams(1);
        OamBuilder::OamWithSize<16, 16>(hx, hy, _favHeartVramOffset >> 7)
            .WithPalette16(heartPalRow)
            .WithPriority(graphicsContext.GetPriority())
            .Build(heartOam[0]);
    }

    if (_icon)
    {
        _icon->SetPosition(6 + _position.x, 6 + _position.y);
        _icon->Draw(graphicsContext, cardFill);
    }
}

BannerListItemView::VramToken MaterialBannerListItemView::UploadGraphics(const VramContext& vramContext)
{
    const auto objVramManager = vramContext.GetObjVramManager();
    u32 vramOffset = 0;
    u32 heartOffset = 0;
    if (objVramManager)
    {
        vramOffset = objVramManager->Alloc(
            bannerListItemBg0TilesLen + bannerListItemBg1TilesLen + bannerListItemBg2TilesLen);
        dma_ntrCopy32(3, bannerListItemBg0Tiles,
            objVramManager->GetVramAddress(vramOffset),
            bannerListItemBg0TilesLen);
        dma_ntrCopy32(3, bannerListItemBg1Tiles,
            objVramManager->GetVramAddress(vramOffset + bannerListItemBg0TilesLen),
            bannerListItemBg1TilesLen);
        dma_ntrCopy32(3, bannerListItemBg2Tiles,
            objVramManager->GetVramAddress(vramOffset + bannerListItemBg0TilesLen + bannerListItemBg1TilesLen),
            bannerListItemBg2TilesLen);

        alignas(32) u8 heartTiles[128];
        buildListFavHeartTiles(heartTiles);
        heartOffset = objVramManager->Alloc(sizeof(heartTiles));
        CopyCpu32ToVram(heartTiles, objVramManager->GetVramAddress(heartOffset), sizeof(heartTiles));
    }
    return BannerListItemView::VramToken(vramOffset, heartOffset);
}