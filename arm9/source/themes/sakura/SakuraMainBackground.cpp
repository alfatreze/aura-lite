#include "common.h"
#include <algorithm>
#include <libtwl/mem/memVram.h>
#include "core/Environment.h"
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
    , _burst()
{
    for (int i = 0; i < MAX_PETALS; ++i)
    {
        SpawnPetal(_petals[i], true);
    }
}

void SakuraMainBackground::SetPetalDensity(u8 density)
{
    bool dsi = Environment::IsDsiMode();
    switch (density)
    {
        case 0:  _activePetalCount = 0; break;
        case 1:  _activePetalCount = dsi ? 8 : 6; break;
        case 3:  _activePetalCount = dsi ? MAX_PETALS : 18; break;
        case 2:
        default: _activePetalCount = dsi ? 16 : 12; break;
    }
}

void SakuraMainBackground::SetBackdropFxMode(u8 mode)
{
    _backdropFxMode = (mode <= 3) ? mode : 0;
}

void SakuraMainBackground::AddWindImpulse(s16 deltaPx)
{
    int clamped = std::clamp<int>(deltaPx, -12, 12);
    _windGust = (_windGust + fix32<12>::FromRawValue(clamped * 42))
        .Clamp(fix32<12>::FromRawValue(-5120), fix32<12>::FromRawValue(5120));
}

void SakuraMainBackground::TriggerUnwrapBurst(int originX, int originY)
{
    int ox = std::clamp(originX, 16, 240);
    int oy = std::clamp(originY, 20, 172);
    for (int i = 0; i < MAX_BURST; ++i)
    {
        auto& b = _burst[i];
        u16 theta = static_cast<u16>((i * 65536) / MAX_BURST + gRandomGenerator->NextU32(2200));
        const auto& sc = gSinTable.SinCos(theta);
        s32 spd = static_cast<s32>(gRandomGenerator->NextU32(5500, 12800));
        b.x = fix32<12>(ox);
        b.y = fix32<12>(oy);
        b.vx = fix32<12>::FromRawValue((sc.cos.GetRawValue() * spd) >> 14);
        b.vy = fix32<12>::FromRawValue(((sc.sin.GetRawValue() * spd) >> 14) - 4200);
        b.angle = theta;
        b.angularVel = static_cast<s16>((i & 1 ? 1 : -1) * static_cast<s32>(gRandomGenerator->NextU32(500, 1200)));
        b.size = static_cast<s16>(gRandomGenerator->NextU32(4, 7));
        b.maxLife = static_cast<u8>(gRandomGenerator->NextU32(34, 48));
        b.life = b.maxLife;
        b.kind = static_cast<u8>(i % 3);
    }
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
    _tick++;

    if (_windGust.GetRawValue() != 0)
    {
        _windGust = _windGust * fix32<12>(0.91);
        if (_windGust.Abs() < fix32<12>::FromRawValue(16))
            _windGust = 0;
    }

    if (_backdropFxMode == 0 && _activePetalCount > 0)
    {
        for (int i = 0; i < _activePetalCount; ++i)
        {
            auto& petal = _petals[i];
        const s32 swayRaw = gSinTable.Sin(petal.swayPhase).GetRawValue() >> 5;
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

    for (auto& b : _burst)
    {
        if (b.life == 0)
            continue;
        b.x = b.x + b.vx;
        b.y = b.y + b.vy;
        b.vx = b.vx * fix32<12>(0.95);
        b.vy = b.vy * fix32<12>(0.96) + fix32<12>::FromRawValue(210);
        b.angle = static_cast<u16>(b.angle + b.angularVel);
        b.life--;
    }
}

void SakuraMainBackground::Draw(GraphicsContext& graphicsContext)
{
    (void)graphicsContext;

    Gx::MtxIdentity();
    Gx::TexImageParam(0, false, false, false, false, GX_TEXSIZE_8,
        GX_TEXSIZE_8, GX_TEXFMT_NONE, false, GX_TEXGEN_NONE);

    // 1. 3-stop atmospheric gradient sky (Z = 500)
    const Rgb<5, 5, 5> topColor(_materialColorScheme->inverseOnSurface);
    const Rgb<5, 5, 5> midColor(RgbMixer::Lerp(
        _materialColorScheme->inverseOnSurface,
        _materialColorScheme->secondaryContainer,
        24, 100));
    const Rgb<5, 5, 5> bottomColor(RgbMixer::Lerp(
        _materialColorScheme->secondaryContainer,
        _materialColorScheme->primary,
        14, 100));

    Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_FRONT,
        false, false, false, GX_DEPTH_FUNC_LESS, false, 31, 0);

    Gx::Begin(GX_PRIMITIVE_QUAD);
    Gx::Color(topColor);
    EmitScreenVtx16(0, 0, 500);
    Gx::Color(midColor);
    EmitScreenVtx16(0, 108, 500);
    EmitScreenVtx16(256, 108, 500);
    Gx::Color(topColor);
    EmitScreenVtx16(256, 0, 500);

    Gx::Color(midColor);
    EmitScreenVtx16(0, 108, 500);
    Gx::Color(bottomColor);
    EmitScreenVtx16(0, 192, 500);
    EmitScreenVtx16(256, 192, 500);
    Gx::Color(midColor);
    EmitScreenVtx16(256, 108, 500);
    Gx::End();

    // 2. Soft centered Aura radial glow quad fan (Z = 494)
    {
        const Rgb<5, 5, 5> glowCore(_materialColorScheme->primary);
        const Rgb<5, 5, 5> glowEdge(midColor);
        constexpr int cx = 128, cy = 96, rx = 112, ry = 76;
        Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_FRONT,
            false, false, false, GX_DEPTH_FUNC_LESS, false, 5, 1);
        Gx::Begin(GX_PRIMITIVE_TRIANGLE);
        static constexpr s8 kOctX[9] = { 0, 72, 100, 72, 0, -72, -100, -72, 0 };
        static constexpr s8 kOctY[9] = { -100, -72, 0, 72, 100, 72, 0, -72, -100 };
        for (int s = 0; s < 8; ++s)
        {
            Gx::Color(glowCore);
            EmitScreenVtx16(cx, cy, 494);
            Gx::Color(glowEdge);
            EmitScreenVtx16(cx + (rx * kOctX[s]) / 100, cy + (ry * kOctY[s]) / 100, 494);
            EmitScreenVtx16(cx + (rx * kOctX[s + 1]) / 100, cy + (ry * kOctY[s + 1]) / 100, 494);
        }
        Gx::End();
    }

    // 3. Selected DS Backdrop FX Layer (Z = 480)
    if (_backdropFxMode == 0 && _activePetalCount > 0)
    {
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
    }
    else if (_backdropFxMode == 1)
    {
        // Silk Wave (Lite): 2 whisper-soft GX wave ribbons x 16 segments (low alpha fill + gossamer crest)
        const Rgb<5, 5, 5> backRibbonCol(_materialColorScheme->primary);
        const Rgb<5, 5, 5> frontRibbonCol(RgbMixer::Lerp(
            _materialColorScheme->primary, _materialColorScheme->secondaryContainer, 45, 100));
        const Rgb<5, 5, 5> crestCol(RgbMixer::Lerp(
            _materialColorScheme->primary, Rgb<8, 8, 8>(255, 255, 255), 35, 100));

        for (int r = 0; r < 2; ++r)
        {
            const Rgb<5, 5, 5> ribbonCol = (r == 0) ? backRibbonCol : frontRibbonCol;
            const s16 baseY = (r == 0) ? 132 : 148;
            const int amp = (r == 0) ? 7 : 6;
            const u16 timePhase = static_cast<u16>(_tick * (r == 0 ? 220 : 280) + r * 18000);
            constexpr int SEGS = 16;

            // Whisper-soft fill body (alpha = 3/31 ~ 9%)
            Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_BOTH,
                false, false, false, GX_DEPTH_FUNC_LESS, false, 3, 2);
            Gx::Begin(GX_PRIMITIVE_QUAD);
            for (int s = 0; s < SEGS; ++s)
            {
                s16 x0 = static_cast<s16>(s * 16);
                s16 x1 = static_cast<s16>((s + 1) * 16);
                u16 p0 = static_cast<u16>(timePhase + s * 4096);
                u16 p1 = static_cast<u16>(timePhase + (s + 1) * 4096);
                s16 y0 = static_cast<s16>(baseY + ((gSinTable.Sin(p0).GetRawValue() * amp) >> 12));
                s16 y1 = static_cast<s16>(baseY + ((gSinTable.Sin(p1).GetRawValue() * amp) >> 12));

                Gx::Color(ribbonCol);
                EmitScreenVtx16(x0, y0, 480);
                EmitScreenVtx16(x1, y1, 480);
                Gx::Color(bottomColor);
                EmitScreenVtx16(x1, 192, 480);
                EmitScreenVtx16(x0, 192, 480);
            }
            Gx::End();

            // Gossamer 2px crest highlight (alpha = 7/31 ~ 22%)
            Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_BOTH,
                false, false, false, GX_DEPTH_FUNC_LESS, false, 7, 2);
            Gx::Begin(GX_PRIMITIVE_QUAD);
            Gx::Color(crestCol);
            for (int s = 0; s < SEGS; ++s)
            {
                s16 x0 = static_cast<s16>(s * 16);
                s16 x1 = static_cast<s16>((s + 1) * 16);
                u16 p0 = static_cast<u16>(timePhase + s * 4096);
                u16 p1 = static_cast<u16>(timePhase + (s + 1) * 4096);
                s16 y0 = static_cast<s16>(baseY + ((gSinTable.Sin(p0).GetRawValue() * amp) >> 12));
                s16 y1 = static_cast<s16>(baseY + ((gSinTable.Sin(p1).GetRawValue() * amp) >> 12));
                EmitScreenVtx16(x0, y0, 479);
                EmitScreenVtx16(x1, y1, 479);
                EmitScreenVtx16(x1, y1 + 2, 479);
                EmitScreenVtx16(x0, y0 + 2, 479);
            }
            Gx::End();
        }
    }
    else if (_backdropFxMode == 2)
    {
        // Starlight Bokeh (Lite): 8 crisp rising starlight motes across 2 depth speeds
        const Rgb<5, 5, 5> moteCore(RgbMixer::Lerp(_materialColorScheme->primary, Rgb<8, 8, 8>(255, 255, 255), 50, 100));
        const Rgb<5, 5, 5> moteHalo(_materialColorScheme->primary);
        for (int i = 0; i < 8; ++i)
        {
            const int nearPlane = (i & 1);
            const s16 rad = nearPlane ? 6 : 4;
            const s32 yTravel = static_cast<s32>((_tick * (nearPlane ? 2 : 1) + i * 29) % 216);
            const s16 my = static_cast<s16>(204 - yTravel);
            const s16 sway = static_cast<s16>((gSinTable.Sin(static_cast<u16>(_tick * 240 + i * 9100)).GetRawValue() * 5) >> 12);
            const s16 mx = static_cast<s16>(18 + ((i * 31) % 220) + sway + (_windGust.Int() >> 1));

            Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_BOTH,
                false, false, false, GX_DEPTH_FUNC_LESS, false, nearPlane ? 5 : 4, 2);
            Gx::Begin(GX_PRIMITIVE_QUAD);
            Gx::Color(moteHalo);
            EmitScreenVtx16(mx, my - rad, 480);
            EmitScreenVtx16(mx + rad, my, 480);
            EmitScreenVtx16(mx, my + rad, 480);
            EmitScreenVtx16(mx - rad, my, 480);
            Gx::End();

            Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_BOTH,
                false, false, false, GX_DEPTH_FUNC_LESS, false, 12, 2);
            Gx::Begin(GX_PRIMITIVE_QUAD);
            Gx::Color(moteCore);
            EmitScreenVtx16(mx, my - (rad / 2), 479);
            EmitScreenVtx16(mx + (rad / 2), my, 479);
            EmitScreenVtx16(mx, my + (rad / 2), 479);
            EmitScreenVtx16(mx - (rad / 2), my, 479);
            Gx::End();
        }
    }

    // 4. 4-Beat Unwrap Burst Particles (Z = 420, in front of grid icons)
    const Rgb<5, 5, 5> goldColor(Rgb<8, 8, 8>(255, 220, 118));
    const Rgb<5, 5, 5> sparkWhite(Rgb<8, 8, 8>(255, 246, 252));
    const Rgb<5, 5, 5> roseBurst(_materialColorScheme->primary);

    for (const auto& b : _burst)
    {
        if (b.life == 0)
            continue;
        u8 alpha = static_cast<u8>(std::clamp<int>((static_cast<int>(b.life) * 28) / std::max<int>(1, b.maxLife), 2, 28));
        const auto& sc = gSinTable.SinCos(b.angle);
        const s32 cosVal = sc.cos.GetRawValue();
        const s32 sinVal = sc.sin.GetRawValue();
        const s32 r = b.size;
        const s32 w = (b.kind == 1) ? std::max<s32>(2, r / 2) : (r * 3) / 5;

        const s32 ax = (r * cosVal) >> 2;
        const s32 ay = (r * sinVal) >> 2;
        const s32 bx = -(w * sinVal) >> 2;
        const s32 by = (w * cosVal) >> 2;
        const s32 px = b.x.GetRawValue();
        const s32 py = b.y.GetRawValue();

        Gx::PolygonAttr(GX_LIGHTMASK_NONE, GX_POLYGON_MODE_MODULATE, GX_DISPLAY_MODE_BOTH,
            false, false, false, GX_DEPTH_FUNC_LESS, false, alpha, 3);
        Gx::Begin(GX_PRIMITIVE_QUAD);
        Gx::Color(b.kind == 2 ? goldColor : (b.kind == 1 ? sparkWhite : roseBurst));
        EmitOrthoVtx16(px + ax, py + ay, 420);
        EmitOrthoVtx16(px + bx, py + by, 420);
        EmitOrthoVtx16(px - ax, py - ay, 420);
        EmitOrthoVtx16(px - bx, py - by, 420);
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
