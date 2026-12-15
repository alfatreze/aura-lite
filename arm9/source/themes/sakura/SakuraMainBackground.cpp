#include "common.h"
#include <algorithm>
#include <libtwl/mem/memVram.h>
#include "core/math/Rgb.h"
#include "core/math/RgbMixer.h"
#include "gui/Gx.h"
#include "gui/GraphicsContext.h"
#include "../ITheme.h"
#include "../material/MaterialColorScheme.h"
#include "SakuraMainBackground.h"

namespace
{
    inline void EmitOrthoVtx16(s32 xFixed12, s32 yFixed12, s16 zOrtho)
    {
        gx_vtx16(
            static_cast<s16>(xFixed12 >> 6),
            static_cast<s16>(yFixed12 >> 9),
            static_cast<s16>(zOrtho << 6));
    }

    inline void EmitScreenVtx16(s16 x, s16 y, s16 zOrtho)
    {
        gx_vtx16(
            static_cast<s16>(x << 6),
            static_cast<s16>(y << 3),
            static_cast<s16>(zOrtho << 6));
    }
}

SakuraMainBackground::SakuraMainBackground(const MaterialColorScheme* materialColorScheme)
    : _materialColorScheme(materialColorScheme)
    , _petals()
{
    for (int i = 0; i < MAX_PETALS; ++i)
    {
        SpawnPetal(_petals[i], true);
    }
}

void SakuraMainBackground::SetPetalDensity(u8 density)
{
    switch (density)
    {
        case 0:  _activePetalCount = 0; break;
        case 1:  _activePetalCount = 6; break;
        case 3:  _activePetalCount = MAX_PETALS; break;
        case 2:
        default: _activePetalCount = 12; break;
    }
}

void SakuraMainBackground::AddWindImpulse(s16 deltaPx)
{
    int clamped = std::clamp<int>(deltaPx, -12, 12);
    _windGust = (_windGust + fix32<12>::FromRawValue(clamped * 42))
        .Clamp(fix32<12>::FromRawValue(-5120), fix32<12>::FromRawValue(5120));
}

void SakuraMainBackground::SpawnPetal(Petal& petal, bool initialSpread)
{
    const int spawnX = static_cast<int>(gRandomGenerator->NextU32(256));
    const int spawnY = initialSpread
        ? static_cast<int>(gRandomGenerator->NextU32(192))
        : -static_cast<int>(gRandomGenerator->NextU32(4, 14));

    petal.x = fix32<12>(spawnX);
    petal.y = fix32<12>(spawnY);
    const s32 driftRaw = static_cast<s32>(gRandomGenerator->NextU32(768)) - 256;
    petal.vx = fix32<12>::FromRawValue(driftRaw);
    petal.vy = fix32<12>::FromRawValue(static_cast<s32>(gRandomGenerator->NextU32(1024, 2432)));
    petal.angle = static_cast<u16>(gRandomGenerator->NextU32(65536));
    const s32 spinSign = (gRandomGenerator->NextU32(2) == 0) ? 1 : -1;
    petal.angularVel = static_cast<s16>(spinSign * static_cast<s32>(gRandomGenerator->NextU32(160, 420)));
    petal.swayPhase = static_cast<u16>(gRandomGenerator->NextU32(65536));
    petal.swayFreq = static_cast<u16>(gRandomGenerator->NextU32(320, 720));
    petal.size = static_cast<s16>(gRandomGenerator->NextU32(4, 7));
    petal.alpha = static_cast<u8>(gRandomGenerator->NextU32(11, 20));
    petal.tintAlt = (gRandomGenerator->NextU32(3) == 0);
}

void SakuraMainBackground::Update()
{
    if (_windGust.GetRawValue() != 0)
    {
        _windGust = _windGust * fix32<12>(0.91);
        if (_windGust.Abs() < fix32<12>::FromRawValue(16))
            _windGust = 0;
    }

    for (int i = 0; i < _activePetalCount; ++i)
    {
        auto& petal = _petals[i];
        const s32 swayRaw = gSinTable.Sin(petal.swayPhase).GetRawValue() >> 5;
        // Larger foreground petals catch slightly more scroll breeze
        const fix32<12> depthWind = _windGust * (petal.size >= 6 ? fix32<12>(1.15) : fix32<12>(0.75));
        petal.x = petal.x + petal.vx + depthWind + fix32<12>::FromRawValue(swayRaw);
        petal.y = petal.y + petal.vy;
        petal.angle = static_cast<u16>(petal.angle + petal.angularVel);
        petal.swayPhase = static_cast<u16>(petal.swayPhase + petal.swayFreq);

        const s32 px = petal.x.Int();
        const s32 py = petal.y.Int();
        if (py > 204 || px < -18 || px > 274)
        {
            SpawnPetal(petal, false);
        }
    }
}

void SakuraMainBackground::Draw(GraphicsContext& graphicsContext)
{
    (void)graphicsContext;

    Gx::MtxIdentity();
    Gx::TexImageParam(0, false, false, false, false, GX_TEXSIZE_8,
        GX_TEXSIZE_8, GX_TEXFMT_NONE, false, GX_TEXGEN_NONE);

    // 1. 3-stop atmospheric gradient sky (Z = 500): deep backdrop -> mid container -> warm horizon blush
    const Rgb<5, 5, 5> topColor(_materialColorScheme->inverseOnSurface);
    const Rgb<5, 5, 5> midColor(RgbMixer::Lerp(
        _materialColorScheme->inverseOnSurface,
        _materialColorScheme->secondaryContainer,
        32, 100));
    const Rgb<5, 5, 5> bottomColor(RgbMixer::Lerp(
        _materialColorScheme->secondaryContainer,
        _materialColorScheme->primary,
        16, 100));

    Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_FRONT,
        false, false, false, GX_DEPTH_FUNC_LESS, false, 31, 0);

    Gx::Begin(GX_PRIMITIVE_QUAD);
    Gx::Color(topColor);
    EmitScreenVtx16(0, 0, 500);
    Gx::Color(midColor);
    EmitScreenVtx16(0, 114, 500);
    EmitScreenVtx16(256, 114, 500);
    Gx::Color(topColor);
    EmitScreenVtx16(256, 0, 500);

    Gx::Color(midColor);
    EmitScreenVtx16(0, 114, 500);
    Gx::Color(bottomColor);
    EmitScreenVtx16(0, 192, 500);
    EmitScreenVtx16(256, 192, 500);
    Gx::Color(midColor);
    EmitScreenVtx16(256, 114, 500);
    Gx::End();

    if (_activePetalCount <= 0)
    {
        Gx::Color(31, 31, 31);
        return;
    }

    // 2. 3D tumbling translucent sakura petals (Z = 480)
    const Rgb<8, 8, 8> primaryPetal8 = RgbMixer::Lerp(
        _materialColorScheme->primary,
        Rgb<8, 8, 8>(255, 224, 236),
        1, 2);
    const Rgb<8, 8, 8> altPetal8 = RgbMixer::Lerp(
        _materialColorScheme->primary,
        _materialColorScheme->surfaceBright,
        3, 5);
    const Rgb<5, 5, 5> primaryPetalColor(primaryPetal8);
    const Rgb<5, 5, 5> altPetalColor(altPetal8);

    for (int i = 0; i < _activePetalCount; ++i)
    {
        const auto& petal = _petals[i];
        const auto& sc = gSinTable.SinCos(petal.angle);
        const s32 cosVal = sc.cos.GetRawValue();
        const s32 sinVal = sc.sin.GetRawValue();

        // Foreshorten width using double-frequency flutter cosine (~35%..100%)
        s32 flutter = std::abs(gSinTable.Cos(static_cast<u16>(petal.swayPhase << 1)).GetRawValue());
        s32 scalePct = 35 + ((flutter * 65) >> 14);

        const s32 len = petal.size;
        const s32 widRaw = (((petal.size * 3) / 5 + 1) * scalePct) / 100;
        const s32 wid = widRaw < 1 ? 1 : widRaw;

        const s32 ax = (len * cosVal) >> 2;
        const s32 ay = (len * sinVal) >> 2;
        const s32 bx = -(wid * sinVal) >> 2;
        const s32 by = (wid * cosVal) >> 2;

        const s32 px = petal.x.GetRawValue();
        const s32 py = petal.y.GetRawValue();

        Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_BOTH,
            false, false, false, GX_DEPTH_FUNC_LESS, false, petal.alpha, 2);
        Gx::Begin(GX_PRIMITIVE_QUAD);
        Gx::Color(petal.tintAlt ? altPetalColor : primaryPetalColor);
        EmitOrthoVtx16(px + ax, py + ay, 480);
        EmitOrthoVtx16(px - (ax / 3) + bx, py - (ay / 3) + by, 480);
        EmitOrthoVtx16(px - ((ax * 3) / 4), py - ((ay * 3) / 4), 480);
        EmitOrthoVtx16(px - (ax / 3) - bx, py - (ay / 3) - by, 480);
        Gx::End();
    }

    Gx::Color(31, 31, 31);
}

void SakuraMainBackground::LoadResources(const ITheme& theme, const VramContext& vramContext)
{
    (void)theme;
    (void)vramContext;
    mem_setVramAMapping(MEM_VRAM_AB_LCDC);
    *(vu32*)0x06800000 = 0;
    mem_setVramAMapping(MEM_VRAM_AB_TEX_SLOT_1);
}
